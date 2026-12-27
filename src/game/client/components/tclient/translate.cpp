#include <base/time.h>
#include "translate.h"

#include <base/dbg.h>
#include <base/log.h>

#include <engine/shared/json.h>
#include <engine/shared/jsonwriter.h>
#include <engine/shared/protocol.h>

#include <game/client/gameclient.h>
#include <game/client/lineinput.h>
#include <game/localization.h>

#include <algorithm>
#include <memory>
#include <string>

// Prefer word boundaries, never cut through a UTF-8 code point.
static size_t SplitAt(const std::string &Text, size_t Limit)
{
	if(Text.size() <= Limit)
		return Text.size();
	const size_t Space = Text.rfind(' ', Limit);
	if(Space != std::string::npos && Space >= Limit / 2)
		return Space;
	while(Limit && (Text[Limit] & 0xc0) == 0x80)
		--Limit;
	return Limit;
}

const char *ITranslateBackend::EncodeTarget(const char *pTarget) const
{
	if(!pTarget || pTarget[0] == '\0')
		return DefaultConfig::TcTranslateTarget;
	return pTarget;
}

bool ITranslateBackend::CompareTargets(const char *pA, const char *pB) const
{
	if(pA == pB) // if(!pA && !pB)
		return true;
	if(!pA || !pB)
		return false;
	if(str_comp_nocase(EncodeTarget(pA), EncodeTarget(pB)) == 0)
		return true;
	return false;
}

class ITranslateBackendHttp : public ITranslateBackend
{
protected:
	IHttp &m_Http;
	std::string m_Source, m_Target;
	std::vector<std::string> m_vInput;
	size_t m_Current = 0;
	int m_Retries = 0;
	int64_t m_RetryAt = 0;
	std::string m_Output;
	std::shared_ptr<IHttpRequest> m_pHttpRequest;
	virtual bool ParseResponse(CTranslateResponse &Out) = 0;
	virtual void StartRequest() = 0;

	ITranslateBackendHttp(IHttp &Http, const char *pText, const char *pSource, const char *pTarget, const char *pName) :
		ITranslateBackend(pName), m_Http(Http), m_Source(*pSource ? pSource : "auto"),
		m_Target(EncodeTarget(pTarget)), m_vInput{pText}
	{
	}

	void Run(std::unique_ptr<IHttpRequest> pRequest)
	{
		pRequest->HideUrl();
		pRequest->LogProgress(HTTPLOG::FAILURE);
		pRequest->FailOnErrorStatus(false);
		pRequest->Timeout(CTimeout{4000, 8000, 0, 0});
		pRequest->MaxResponseSize(65536);
		m_pHttpRequest = std::move(pRequest);
		m_Http.Run(m_pHttpRequest);
	}

public:
	std::optional<bool> Update(CTranslateResponse &Out) override
	{
		if(!m_pHttpRequest)
		{
			if(time_get() >= m_RetryAt)
				StartRequest();
			return std::nullopt;
		}
		const EHttpState State = m_pHttpRequest->State();
		if(State == EHttpState::RUNNING || State == EHttpState::QUEUED)
			return std::nullopt;
		if(State != EHttpState::DONE)
		{
			str_copy(Out.m_Text, State == EHttpState::ABORTED ? "Request cancelled" : m_pHttpRequest->TransportError());
			return false;
		}
		const int Status = m_pHttpRequest->StatusCode();
		auto &Input = m_vInput[m_Current];
		if((Status == 413 || Status == 414) && Input.size() >= 8 && m_vInput.size() < 8)
		{
			const size_t Cut = SplitAt(Input, Input.size() / 2);
			std::string Rest = Input.substr(Cut + (Input[Cut] == ' '));
			Input.resize(Cut);
			m_vInput.insert(m_vInput.begin() + m_Current + 1, std::move(Rest));
			StartRequest();
			return std::nullopt;
		}
		if(Status == 429 && m_Retries < 3)
		{
			m_RetryAt = time_get() + time_freq() * (1 << m_Retries++);
			m_pHttpRequest.reset();
			return std::nullopt;
		}
		if(Status != 200)
		{
			const char *pReason = Status == 429 ? "лимит запросов" :
				Status == 401 || Status == 403 ? "доступ запрещён" :
				Status == 413 || Status == 414 ? "превышен лимит сервиса" :
				Status >= 500 ? "сбой сервиса" : "запрос отклонён";
			str_format(Out.m_Text, sizeof(Out.m_Text), "HTTP %d (%s)", Status, pReason);
			return false;
		}
		if(!ParseResponse(Out))
			return false;
		if(!m_Output.empty())
			m_Output += ' ';
		m_Output += Out.m_Text;
		if(m_Output.size() >= sizeof(Out.m_Text))
		{
			str_copy(Out.m_Text, "Translation exceeds 1023 bytes");
			return false;
		}
		if(++m_Current < m_vInput.size())
		{
			StartRequest();
			return std::nullopt;
		}
		str_copy(Out.m_Text, m_Output.c_str());
		return true;
	}
	~ITranslateBackendHttp() override
	{
		if(m_pHttpRequest)
			m_pHttpRequest->Abort();
	}
};

class CTranslateBackendLibretranslate : public ITranslateBackendHttp
{
private:
	bool ParseResponseJson(const json_value *pObj, CTranslateResponse &Out)
	{
		if(!pObj)
		{
			str_copy(Out.m_Text, "Response is not JSON");
			return false;
		}

		if(pObj->type != json_object)
		{
			str_copy(Out.m_Text, "Response is not object");
			return false;
		}

		const json_value *pError = json_object_get(pObj, "error");
		if(pError != &json_value_none)
		{
			if(pError->type != json_string)
				str_copy(Out.m_Text, "Error is not string");
			else
				str_copy(Out.m_Text, pError->u.string.ptr);
			return false;
		}

		const json_value *pTranslatedText = json_object_get(pObj, "translatedText");
		if(pTranslatedText == &json_value_none)
		{
			str_copy(Out.m_Text, "No translatedText");
			return false;
		}
		if(pTranslatedText->type != json_string)
		{
			str_copy(Out.m_Text, "translatedText is not string");
			return false;
		}

		const json_value *pDetectedLanguage = json_object_get(pObj, "detectedLanguage");
		if(pDetectedLanguage == &json_value_none)
		{
			// With an explicit source LibreTranslate omits detectedLanguage.
			str_copy(Out.m_Text, pTranslatedText->u.string.ptr);
			return Out.m_Text[0] != '\0';
		}
		if(pDetectedLanguage->type != json_object)
		{
			str_copy(Out.m_Text, "pDetectedLanguage is not object");
			return false;
		}

		const json_value *pConfidence = json_object_get(pDetectedLanguage, "confidence");
		if(pConfidence == &json_value_none || ((pConfidence->type == json_double && pConfidence->u.dbl == 0.0f) ||
							      (pConfidence->type == json_integer && pConfidence->u.integer == 0)))
		{
			str_copy(Out.m_Text, "Unknown language");
			return false;
		}

		const json_value *pLanguage = json_object_get(pDetectedLanguage, "language");
		if(pLanguage == &json_value_none)
		{
			str_copy(Out.m_Text, "No language");
			return false;
		}
		if(pLanguage->type != json_string)
		{
			str_copy(Out.m_Text, "language is not string");
			return false;
		}

		str_copy(Out.m_Text, pTranslatedText->u.string.ptr);
		str_copy(Out.m_Language, pLanguage->u.string.ptr);

		return true;
	}

protected:
	bool ParseResponse(CTranslateResponse &Out) override
	{
		json_value *pObj = m_pHttpRequest->ResultJson();
		bool Res = ParseResponseJson(pObj, Out);
		json_value_free(pObj);
		return Res;
	}
	std::string m_Endpoint;
	std::string m_Key;

public:
	CTranslateBackendLibretranslate(IHttp &Http, const char *pText, const char *pSource, const char *pTargetLang, const char *pName) :
		ITranslateBackendHttp(Http, pText, pSource, pTargetLang, pName),
		m_Endpoint(g_Config.m_TcTranslateEndpoint[0] ? g_Config.m_TcTranslateEndpoint : "http://localhost:5000/translate"),
		m_Key(g_Config.m_TcTranslateKey)
	{
	}

private:
	void StartRequest() override
	{
		CJsonStringWriter Json = CJsonStringWriter();
		Json.BeginObject();
		Json.WriteAttribute("q");
		Json.WriteStrValue(m_vInput[m_Current].c_str());
		Json.WriteAttribute("source");
		Json.WriteStrValue(m_Source.c_str());
		Json.WriteAttribute("target");
		Json.WriteStrValue(m_Target.c_str());
		Json.WriteAttribute("format");
		Json.WriteStrValue("text");
		if(!m_Key.empty())
		{
			Json.WriteAttribute("api_key");
			Json.WriteStrValue(m_Key.c_str());
		}
		Json.EndObject();
		Run(HttpPostJson(m_Endpoint.c_str(), Json.GetOutputString().c_str()));
	}
};

// Talks directly to Google's free, unofficial (undocumented) translate
// endpoint -- this is the same endpoint the now-defunct FreeTranslateAPI
// (ftapi.pythonanywhere.com) used to wrap, without needing a third-party
// mirror to stay up. See https://github.com/TaterClient/TClient/pull/203
// for context on why the old FTApi-wrapping backend was removed instead of
// just re-pointed: its hosting is gone, and anyone who wants a self-hosted
// option already has the LibreTranslate backend for that.
class CTranslateBackendGoogle : public ITranslateBackendHttp
{
private:
	bool ParseResponseJson(const json_value *pObj, CTranslateResponse &Out)
	{
		if(!pObj)
		{
			str_copy(Out.m_Text, "Response is not JSON");
			return false;
		}
		if(pObj->type != json_array || json_array_length(pObj) < 1)
		{
			str_copy(Out.m_Text, "Unexpected response format");
			return false;
		}

		const json_value *pSentences = json_array_get(pObj, 0);
		if(!pSentences || pSentences->type != json_array)
		{
			str_copy(Out.m_Text, "No translated sentences");
			return false;
		}

		char aText[sizeof(Out.m_Text)] = "";
		const int NumSentences = json_array_length(pSentences);
		for(int i = 0; i < NumSentences; i++)
		{
			const json_value *pSentence = json_array_get(pSentences, i);
			if(!pSentence || pSentence->type != json_array || json_array_length(pSentence) < 1)
				continue;
			const json_value *pChunk = json_array_get(pSentence, 0);
			if(!pChunk || pChunk->type != json_string)
				continue;
			str_append(aText, pChunk->u.string.ptr);
		}
		if(aText[0] == '\0')
		{
			str_copy(Out.m_Text, "Empty translation");
			return false;
		}

		const json_value *pLanguage = json_array_length(pObj) > 2 ? json_array_get(pObj, 2) : nullptr;
		if(pLanguage && pLanguage->type == json_string)
			str_copy(Out.m_Language, pLanguage->u.string.ptr);

		str_copy(Out.m_Text, aText);
		return true;
	}

protected:
	bool ParseResponse(CTranslateResponse &Out) override
	{
		json_value *pObj = m_pHttpRequest->ResultJson();
		bool Res = ParseResponseJson(pObj, Out);
		json_value_free(pObj);
		return Res;
	}

public:
	CTranslateBackendGoogle(IHttp &Http, const char *pText, const char *pSource, const char *pTargetLang, const char *pName) :
		ITranslateBackendHttp(Http, pText, pSource, pTargetLang, pName)
	{
	}

private:
	void StartRequest() override
	{
		char aText[MAX_CHAT_LENGTH * 3 + 1], aSource[64], aTarget[64];
		EscapeUrl(aText, m_vInput[m_Current].c_str());
		EscapeUrl(aSource, m_Source.c_str());
		EscapeUrl(aTarget, m_Target.c_str());
		char aUrl[1024];
		str_format(aUrl, sizeof(aUrl), "https://translate.googleapis.com/translate_a/single?client=gtx&sl=%s&tl=%s&dt=t&q=%s", aSource, aTarget, aText);
		Run(HttpGet(aUrl));
	}
};

// Per-backend supported-language lists for the settings menu -- Google
// supports far more languages than a typical self-hosted LibreTranslate
// instance, so these are deliberately not one shared list. Both are curated
// subsets (Google supports 100+ languages; LibreTranslate's exact set
// depends on which models a given self-hosted instance has installed), not
// a claim of exhaustive coverage.
static const std::vector<STranslateLanguage> s_vGoogleLanguages = {
	{"Abkhaz", "ab"},
	{"Acehnese", "ace"},
	{"Acholi", "ach"},
	{"Afar", "aa"},
	{"Afrikaans", "af"},
	{"Albanian", "sq"},
	{"Alur", "alz"},
	{"Amharic", "am"},
	{"Arabic", "ar"},
	{"Armenian", "hy"},
	{"Assamese", "as"},
	{"Awadhi", "awa"},
	{"Aymara", "ay"},
	{"Azerbaijani", "az"},
	{"Balinese", "ban"},
	{"Baluchi", "bal"},
	{"Bambara", "bm"},
	{"Baoulé", "bci"},
	{"Bashkir", "ba"},
	{"Basque", "eu"},
	{"Batak Karo", "btx"},
	{"Batak Simalungun", "bts"},
	{"Batak Toba", "bbc"},
	{"Belarusian", "be"},
	{"Bemba", "bem"},
	{"Bengali", "bn"},
	{"Betawi", "bew"},
	{"Bhojpuri", "bho"},
	{"Bikol", "bik"},
	{"Bosnian", "bs"},
	{"Breton", "br"},
	{"Bulgarian", "bg"},
	{"Buryat", "bua"},
	{"Cantonese", "yue"},
	{"Catalan", "ca"},
	{"Cebuano", "ceb"},
	{"Chamorro", "ch"},
	{"Chechen", "ce"},
	{"Chichewa", "ny"},
	{"Chinese (Simplified)", "zh"},
	{"Chinese (Traditional)", "zh-TW"},
	{"Chokwe", "cjk"},
	{"Chuvash", "cv"},
	{"Corsican", "co"},
	{"Crimean Tatar", "crh"},
	{"Croatian", "hr"},
	{"Czech", "cs"},
	{"Danish", "da"},
	{"Divehi", "dv"},
	{"Dogri", "doi"},
	{"Dombe", "dov"},
	{"Dutch", "nl"},
	{"Dzongkha", "dz"},
	{"English", "en"},
	{"Esperanto", "eo"},
	{"Estonian", "et"},
	{"Ewe", "ee"},
	{"Faroese", "fo"},
	{"Fijian", "fj"},
	{"Filipino", "tl"},
	{"Finnish", "fi"},
	{"Fon", "fon"},
	{"French", "fr"},
	{"Frisian", "fy"},
	{"Friulian", "fur"},
	{"Fulani", "ff"},
	{"Ga", "gaa"},
	{"Galician", "gl"},
	{"Georgian", "ka"},
	{"German", "de"},
	{"Greek", "el"},
	{"Greenlandic", "kl"},
	{"Guarani", "gn"},
	{"Gujarati", "gu"},
	{"Haitian Creole", "ht"},
	{"Hakha Chin", "cnh"},
	{"Hausa", "ha"},
	{"Hawaiian", "haw"},
	{"Hebrew", "he"},
	{"Hiligaynon", "hil"},
	{"Hindi", "hi"},
	{"Hmong", "hmn"},
	{"Hungarian", "hu"},
	{"Hunsrik", "hrx"},
	{"Iban", "iba"},
	{"Icelandic", "is"},
	{"Igbo", "ig"},
	{"Ilocano", "ilo"},
	{"Indonesian", "id"},
	{"Irish", "ga"},
	{"Italian", "it"},
	{"Jamaican Patois", "jam"},
	{"Japanese", "ja"},
	{"Javanese", "jw"},
	{"Jingpo", "kac"},
	{"Kannada", "kn"},
	{"Kanuri", "kr"},
	{"Kapampangan", "pam"},
	{"Kazakh", "kk"},
	{"Khasi", "kha"},
	{"Khmer", "km"},
	{"Kiga", "cgg"},
	{"Kikongo", "kg"},
	{"Kinyarwanda", "rw"},
	{"Kituba", "ktu"},
	{"Kokborok", "trp"},
	{"Komi", "kv"},
	{"Konkani", "gom"},
	{"Korean", "ko"},
	{"Krio", "kri"},
	{"Kurdish (Kurmanji)", "ku"},
	{"Kurdish (Sorani)", "ckb"},
	{"Kyrgyz", "ky"},
	{"Lao", "lo"},
	{"Latgalian", "ltg"},
	{"Latin", "la"},
	{"Latvian", "lv"},
	{"Ligurian", "lij"},
	{"Limburgish", "li"},
	{"Lingala", "ln"},
	{"Lithuanian", "lt"},
	{"Lombard", "lmo"},
	{"Luganda", "lg"},
	{"Luo", "luo"},
	{"Luxembourgish", "lb"},
	{"Macedonian", "mk"},
	{"Madurese", "mad"},
	{"Maithili", "mai"},
	{"Makassar", "mak"},
	{"Malagasy", "mg"},
	{"Malay", "ms"},
	{"Malayalam", "ml"},
	{"Maltese", "mt"},
	{"Mam", "mam"},
	{"Manx", "gv"},
	{"Maori", "mi"},
	{"Marathi", "mr"},
	{"Marshallese", "mh"},
	{"Marwadi", "mwr"},
	{"Mauritian Creole", "mfe"},
	{"Meadow Mari", "mhr"},
	{"Meiteilon", "mni-Mtei"},
	{"Minang", "min"},
	{"Mizo", "lus"},
	{"Mongolian", "mn"},
	{"Myanmar", "my"},
	{"NKo", "bm-Nkoo"},
	{"Nahuatl", "nhe"},
	{"Ndau", "ndc"},
	{"Ndebele", "nr"},
	{"Nepalbhasa", "new"},
	{"Nepali", "ne"},
	{"Northern Sotho", "nso"},
	{"Norwegian", "no"},
	{"Nuer", "nus"},
	{"Occitan", "oc"},
	{"Odia", "or"},
	{"Oromo", "om"},
	{"Ossetian", "os"},
	{"Pangasinan", "pag"},
	{"Papiamento", "pap"},
	{"Pashto", "ps"},
	{"Persian", "fa"},
	{"Polish", "pl"},
	{"Portuguese", "pt"},
	{"Portuguese (Portugal)", "pt-PT"},
	{"Punjabi", "pa"},
	{"Punjabi (Shahmukhi)", "pa-Arab"},
	{"Quechua", "qu"},
	{"Romani", "rom"},
	{"Romanian", "ro"},
	{"Rundi", "rn"},
	{"Russian", "ru"},
	{"Sami (North)", "se"},
	{"Samoan", "sm"},
	{"Sango", "sg"},
	{"Sanskrit", "sa"},
	{"Santali", "sat"},
	{"Scots Gaelic", "gd"},
	{"Serbian", "sr"},
	{"Sesotho", "st"},
	{"Seychellois Creole", "crs"},
	{"Shan", "shn"},
	{"Shona", "sn"},
	{"Sicilian", "scn"},
	{"Silesian", "szl"},
	{"Sindhi", "sd"},
	{"Sinhala", "si"},
	{"Slovak", "sk"},
	{"Slovenian", "sl"},
	{"Somali", "so"},
	{"Spanish", "es"},
	{"Sundanese", "su"},
	{"Swahili", "sw"},
	{"Swati", "ss"},
	{"Swedish", "sv"},
	{"Tahitian", "ty"},
	{"Tajik", "tg"},
	{"Tamazight", "ber"},
	{"Tamil", "ta"},
	{"Tatar", "tt"},
	{"Telugu", "te"},
	{"Tetum", "tet"},
	{"Thai", "th"},
	{"Tibetan", "bo"},
	{"Tigrinya", "ti"},
	{"Tiv", "tiv"},
	{"Tok Pisin", "tpi"},
	{"Tongan", "to"},
	{"Tshiluba", "lua"},
	{"Tsonga", "ts"},
	{"Tswana", "tn"},
	{"Tumbuka", "tum"},
	{"Turkish", "tr"},
	{"Turkmen", "tk"},
	{"Tuvan", "tyv"},
	{"Twi", "ak"},
	{"Udmurt", "udm"},
	{"Ukrainian", "uk"},
	{"Urdu", "ur"},
	{"Uyghur", "ug"},
	{"Uzbek", "uz"},
	{"Venda", "ve"},
	{"Venetian", "vec"},
	{"Vietnamese", "vi"},
	{"Waray", "war"},
	{"Welsh", "cy"},
	{"Wolof", "wo"},
	{"Xhosa", "xh"},
	{"Yakut", "sah"},
	{"Yiddish", "yi"},
	{"Yoruba", "yo"},
	{"Yucatec Maya", "yua"},
	{"Zapotec", "zap"},
	{"Zulu", "zu"},
};

static const std::vector<STranslateLanguage> s_vLibretranslateLanguages = {
	{"Arabic", "ar"},
	{"Chinese (Simplified)", "zh"},
	{"Czech", "cs"},
	{"Dutch", "nl"},
	{"English", "en"},
	{"Finnish", "fi"},
	{"French", "fr"},
	{"German", "de"},
	{"Greek", "el"},
	{"Hebrew", "he"},
	{"Hindi", "hi"},
	{"Hungarian", "hu"},
	{"Indonesian", "id"},
	{"Italian", "it"},
	{"Japanese", "ja"},
	{"Korean", "ko"},
	{"Polish", "pl"},
	{"Portuguese", "pt"},
	{"Russian", "ru"},
	{"Spanish", "es"},
	{"Swedish", "sv"},
	{"Turkish", "tr"},
	{"Ukrainian", "uk"},
	{"Vietnamese", "vi"},
};

const std::array<STranslateBackendInfo, 2> g_aTranslateBackends = {{
	{"google", "Google", s_vGoogleLanguages, false},
	{"libretranslate", "LibreTranslate", s_vLibretranslateLanguages, true},
}};

int TranslateLanguageIndex(const std::vector<STranslateLanguage> &vLanguages, const char *pCode)
{
	for(size_t i = 0; i < vLanguages.size(); i++)
		if(str_comp_nocase(pCode, vLanguages[i].m_pCode) == 0)
			return (int)i;
	for(size_t i = 0; i < vLanguages.size(); i++)
		if(str_comp_nocase("en", vLanguages[i].m_pCode) == 0)
			return (int)i;
	return 0;
}

static std::unique_ptr<ITranslateBackend> CreateTranslateBackend(IHttp &Http, const char *pText, const char *pSource, const char *pTargetLang)
{
	for(const STranslateBackendInfo &Backend : g_aTranslateBackends)
	{
		if(str_comp_nocase(g_Config.m_TcTranslateBackend, Backend.m_pValue) != 0)
			continue;
		if(str_comp_nocase(Backend.m_pValue, "libretranslate") == 0)
			return std::make_unique<CTranslateBackendLibretranslate>(Http, pText, pSource, pTargetLang, Backend.m_pName);
		if(str_comp_nocase(Backend.m_pValue, "google") == 0)
			return std::make_unique<CTranslateBackendGoogle>(Http, pText, pSource, pTargetLang, Backend.m_pName);
	}
	return nullptr;
}

void CTranslate::ConTranslate(IConsole::IResult *pResult, void *pUserData)
{
	const char *pName;
	if(pResult->NumArguments() == 0)
		pName = nullptr;
	else
		pName = pResult->GetString(0);

	CTranslate *pThis = static_cast<CTranslate *>(pUserData);
	pThis->Translate(pName);
}

void CTranslate::ConTranslateId(IConsole::IResult *pResult, void *pUserData)
{
	CTranslate *pThis = static_cast<CTranslate *>(pUserData);
	pThis->Translate(pResult->GetInteger(0));
}

void CTranslate::OnConsoleInit()
{
	Console()->Register("translate", "?r[name]", CFGFLAG_CLIENT, ConTranslate, this, "Translate last message (of a given name)");
	Console()->Register("translate_id", "v[id]", CFGFLAG_CLIENT, ConTranslateId, this, "Translate last message of the person with this id");
}

void CTranslate::Translate(int Id, bool ShowProgress)
{
	if(Id < 0 || Id >= (int)std::size(GameClient()->m_aClients))
	{
		GameClient()->m_Chat.Echo("Not a valid ID");
		return;
	}
	const auto &Player = GameClient()->m_aClients[Id];
	if(!Player.m_Active)
	{
		GameClient()->m_Chat.Echo("ID not connected");
		return;
	}
	Translate(Player.m_aName, ShowProgress);
}

void CTranslate::Translate(const char *pName, bool ShowProgress)
{
	CChat::CLine *pLineBest = nullptr;
	if(GameClient()->m_Chat.m_aLines[GameClient()->m_Chat.m_CurrentLine].m_Initialized)
	{
		int ScoreBest = -1;
		for(int i = 0; i < CChat::MAX_LINES; i++)
		{
			CChat::CLine *pLine = &GameClient()->m_Chat.m_aLines[((GameClient()->m_Chat.m_CurrentLine - i) + CChat::MAX_LINES) % CChat::MAX_LINES];
			if(!pLine->m_Initialized || pLine->m_pTranslateResponse || pLine->m_ClientId < 0 ||
				pLine->m_ClientId == GameClient()->m_aLocalIds[0] || pLine->m_ClientId == GameClient()->m_aLocalIds[1])
				continue;
			int Score = 0;
			if(pName)
			{
				if(pLine->m_ClientId == CChat::SERVER_MSG)
					continue;
				if(str_comp(pLine->m_aName, pName) == 0)
					Score = 2;
				else if(str_comp_nocase(pLine->m_aName, pName) == 0)
					Score = 1;
				else
					continue;
			}
			if(Score > ScoreBest)
			{
				ScoreBest = Score;
				pLineBest = pLine;
			}
		}
	}
	if(!pLineBest || pLineBest->m_aText[0] == '\0')
	{
		GameClient()->m_Chat.Echo("No message to translate");
		return;
	}

	Translate(*pLineBest, ShowProgress);
}

void CTranslate::Translate(CChat::CLine &Line, bool ShowProgress)
{
	if(m_vJobs.size() > 15)
	{
		return;
	}

	CTranslateJob Job;
	Job.m_pLine = &Line;
	Job.m_pTranslateResponse = std::make_shared<CTranslateResponse>();
	Job.m_pLine->m_pTranslateResponse = Job.m_pTranslateResponse;
	Job.m_Manual = ShowProgress;
	str_copy(Job.m_aTarget, g_Config.m_TcTranslateTarget);

	Job.m_CacheKey = CacheKey(Line.m_aText, g_Config.m_TcTranslateSource, Job.m_aTarget);
	Job.m_pBackend = CreateTranslateBackend(*Http(), Job.m_pLine->m_aText, g_Config.m_TcTranslateSource, g_Config.m_TcTranslateTarget);
	if(!Job.m_pBackend)
	{
		Line.m_pTranslateResponse.reset();
		GameClient()->m_Chat.Echo("Invalid translate backend");
		return;
	}

	if(ShowProgress)
	{
		str_format(Job.m_pTranslateResponse->m_Text, sizeof(Job.m_pTranslateResponse->m_Text), TCLocalize("%s translating to %s", "translate"), Job.m_pBackend->Name(), g_Config.m_TcTranslateTarget);
		Job.m_pTranslateResponse->m_Pending = true;
	}
	else
	{
		Job.m_pTranslateResponse->m_Text[0] = '\0';
	}

	m_vJobs.emplace_back(std::move(Job));

	if(ShowProgress)
		GameClient()->m_Chat.InvalidateLine(Line);
}

void CTranslate::OnStateChange(int NewState, int OldState)
{
	// Never send a pending translation to a different server.
	m_vJobs.clear();
	m_vCache.clear();
}

// Limit conversational substitutions to whole words in outgoing chat.
// Preserve URLs, names, and unfamiliar words. This is not a second translator.
static std::string ChatStyle(const char *pText, const char *pLang, bool Casual, bool Strip)
{
	static constexpr struct
	{
		const char *m_pLang;
		const char *m_pWord;
		const char *m_pShort;
	} s_aShortcuts[] = {
		{"en", "are", "r"}, {"en", "before", "b4"}, {"en", "tomorrow", "tmrw"},
		{"en", "you", "u"}, {"en", "your", "ur"}, {"en", "please", "pls"},
		{"en", "thanks", "thx"}, {"en", "okay", "ok"}, {"en", "sorry", "sry"},
		{"es", "también", "tmb"}, {"es", "porque", "pq"}, {"es", "gracias", "grx"},
		{"fr", "salut", "slt"}, {"fr", "merci", "mrc"}, {"fr", "beaucoup", "bcp"},
		{"pt", "você", "vc"}, {"pt", "também", "tbm"}, {"pt", "porque", "pq"},
		{"de", "vielleicht", "vllt"}, {"de", "okay", "ok"},
		{"it", "comunque", "cmq"}, {"it", "grazie", "grz"},
		{"ru", "спасибо", "спс"}, {"ru", "пожалуйста", "пж"}, {"ru", "привет", "прив"},
		{"it", "comunque", "cmq"}, {"it", "grazie", "grz"}, {"it", "perché", "xké"},
		{"nl", "alsjeblieft", "ajb"}, {"nl", "misschien", "mss"}, {"sv", "också", "oxå"},
		{"uk", "дякую", "дяк"}, {"uk", "привіт", "прив"}, {"id", "tidak", "gak"},
		{"ja", "ありがとう", "ありがと"}, {"ko", "감사합니다", "ㄱㅅ"}, {"zh", "谢谢", "谢啦"},
		{"tr", "merhaba", "mrb"}, {"pl", "dzięki", "dz"},
	};
	std::string Result;
	auto IsSeparator = [](int c) {
		return c == '.' || c == '!' || c == '?' || c == ',' || c == ';' || c == ':' ||
			c == 0x00a1 || c == 0x00bf || c == 0x3002 || c == 0xff01 || c == 0xff1f || c == 0xff0c;
	};
	while(*pText)
	{
		const char *pStart = pText;
		int c = str_utf8_decode(&pText);
		if(str_utf8_isspace(c))
		{
			Result.append(pStart, pText);
			continue;
		}
		if(IsSeparator(c))
		{
			if(!Strip)
				Result.append(pStart, pText);
			continue;
		}
		const bool Url = str_startswith_nocase(pStart, "https://") || str_startswith_nocase(pStart, "http://");
		while(*pText)
		{
			const char *pNext = pText;
			c = str_utf8_decode(&pNext);
			if(str_utf8_isspace(c) || (!Url && IsSeparator(c)))
				break;
			pText = pNext;
		}
		std::string Word(pStart, pText);
		if(Casual && !Url)
		{
			for(const auto &Shortcut : s_aShortcuts)
			{
				if(str_comp_nocase(pLang, Shortcut.m_pLang) == 0 && str_utf8_comp_nocase(Word.c_str(), Shortcut.m_pWord) == 0)
				{
					Word = Shortcut.m_pShort;
					break;
				}
			}
		}
		Result += Word;
	}
	return Result;
}

std::string CTranslate::CacheKey(const char *pText, const char *pSource, const char *pTarget)
{
	if(m_CacheCredential != g_Config.m_TcTranslateKey)
	{
		m_vCache.clear();
		for(auto &Job : m_vJobs)
			Job.m_CacheKey.clear();
		m_CacheCredential = g_Config.m_TcTranslateKey;
	}
	return std::string(g_Config.m_TcTranslateBackend) + '\0' + g_Config.m_TcTranslateEndpoint + '\0' + pSource + '\0' + pTarget + '\0' + pText;
}

void CTranslate::CheckKey()
{
	if(m_pProbe)
		return;
	m_Probe = {};
	str_copy(m_Probe.m_Text, "Проверка…");
	m_pProbe = std::make_unique<CTranslateBackendLibretranslate>(*Http(), "Hello", "en", "es", "LibreTranslate");
}

void CTranslate::OnRender()
{
	if(m_pProbe)
	{
		if(auto Result = m_pProbe->Update(m_Probe))
		{
			if(*Result)
				str_copy(m_Probe.m_Text, "Запрос принят");
			m_pProbe.reset();
		}
	}
	bool Busy = false;
	auto Advance = [&](CTranslateJob &Job) -> std::optional<bool> {
		if(Busy)
			return std::nullopt;
		for(const auto &Entry : m_vCache)
			if(Entry.first == Job.m_CacheKey)
			{
				*Job.m_pTranslateResponse = Entry.second;
				return true;
			}
		auto Result = Job.m_pBackend->Update(*Job.m_pTranslateResponse);
		Busy = !Result.has_value();
		if(Result.value_or(false) && !Job.m_CacheKey.empty())
		{
			if(m_vCache.size() >= 128)
				m_vCache.erase(m_vCache.begin());
			m_vCache.emplace_back(Job.m_CacheKey, *Job.m_pTranslateResponse);
		}
		return Result;
	};
	if(m_vJobs.empty())
		return;
	bool WaitingForOutgoing = false;
	auto ForEach = [&](CTranslateJob &Job) {
		if(Job.m_IsOutgoing)
		{
			if(WaitingForOutgoing)
				return false;
			auto &Chat = GameClient()->m_Chat;
			if(Job.m_vParts.empty())
			{
				const auto Done = Advance(Job);
				if(!Done.has_value())
				{
					WaitingForOutgoing = true;
					return false;
				}
				const char *pFailure = *Done ? nullptr : Job.m_pTranslateResponse->m_Text;
				if(*Done)
				{
					std::string Result = ChatStyle(Job.m_pTranslateResponse->m_Text, Job.m_aTarget, Job.m_Casual, Job.m_Strip);
					while(!Result.empty())
					{
						const size_t Cut = SplitAt(Result, MAX_CHAT_LENGTH - 1);
						std::string Part = Result.substr(0, Cut);
						Result.erase(0, Cut);
						const char *pStart = str_utf8_skip_whitespaces(Part.c_str());
						if(*pStart == '/')
						{
							pFailure = "перевод похож на команду";
							break;
						}
						if(*pStart)
							Job.m_vParts.emplace_back(pStart);
					}
					if(!pFailure && Job.m_vParts.empty())
						pFailure = "пустой перевод";
				}
				if(pFailure)
				{
					char aError[512];
					str_format(aError, sizeof(aError), "%s → %s: %.240s. Отправлен оригинал.", Job.m_pBackend->Name(), Job.m_aTarget, pFailure);
					Chat.Echo(aError);
					Job.m_vParts.assign(1, Job.m_aOutgoingOriginalText);
				}
			}
			if(Chat.CanQueueChat())
				Chat.SendChatQueued(Job.m_vParts[Job.m_NextPart++].c_str(), Job.m_OutgoingTeam);
			if(Job.m_NextPart < Job.m_vParts.size())
			{
				WaitingForOutgoing = true;
				return false;
			}
			return true;
		}
		if(Job.m_pLine->m_pTranslateResponse != Job.m_pTranslateResponse)
			return true; // Not the same line anymore
		const std::optional<bool> Done = Advance(Job);
		if(!Done.has_value())
			return false; // Keep ongoing tasks
		Job.m_pTranslateResponse->m_Pending = false;
		if(*Done)
		{
			if(str_comp_nocase(Job.m_pLine->m_aText, Job.m_pTranslateResponse->m_Text) == 0) // Check for no translation difference
				Job.m_pTranslateResponse->m_Text[0] = '\0';
		}
		else
		{
			char aBuf[sizeof(Job.m_pTranslateResponse->m_Text)];
			str_format(aBuf, sizeof(aBuf), TCLocalize("%s to %s failed: %s", "translate"), Job.m_pBackend->Name(), Job.m_aTarget, Job.m_pTranslateResponse->m_Text);
			log_warn("translate", "%s", aBuf);
			Job.m_pTranslateResponse->m_Error = true;
			str_copy(Job.m_pTranslateResponse->m_Text, aBuf);
		}
		if(!*Done && !Job.m_Manual)
			Job.m_pLine->m_pTranslateResponse.reset();
		if(Job.m_Manual || (Job.m_pLine->m_pTranslateResponse && Job.m_pTranslateResponse->m_Text[0]))
			GameClient()->m_Chat.InvalidateLine(*Job.m_pLine);
		return true;
	};
	m_vJobs.erase(std::remove_if(m_vJobs.begin(), m_vJobs.end(), ForEach), m_vJobs.end());
}

void CTranslate::AutoTranslate(CChat::CLine &Line)
{
	if(!g_Config.m_TcTranslateAuto)
		return;
	if(Line.m_ClientId < 0 || Line.m_TeamNumber == TEAM_WHISPER_SEND || Client()->State() != IClient::STATE_ONLINE || m_vJobs.size() >= 12)
		return;
	for(const int Id : GameClient()->m_aLocalIds)
	{
		if(Id >= 0 && Id == Line.m_ClientId)
			return;
	}
	Translate(Line, false);
}

bool CTranslate::ChatDoTranslateOutgoing(int Team, const char *pText)
{
	// Don't translate server commands (e.g. "/w name msg"), translating would break their syntax
	if(!g_Config.m_TcTranslateOutgoing || pText[0] == '\0' || *str_utf8_skip_whitespaces(pText) == '/')
		return false;

	if(m_vJobs.size() > 15)
	{
		GameClient()->m_Chat.Echo("Очередь переводов заполнена. Отправка оригинала.");
		return false;
	}

	CTranslateJob Job;
	Job.m_IsOutgoing = true;
	Job.m_OutgoingTeam = Team;
	Job.m_Casual = g_Config.m_TcTranslateCasual;
	Job.m_Strip = g_Config.m_TcTranslateStripPunctuation;
	str_copy(Job.m_aTarget, g_Config.m_TcTranslateOutgoingTarget);
	str_copy(Job.m_aOutgoingOriginalText, pText);
	Job.m_pTranslateResponse = std::make_shared<CTranslateResponse>();

	Job.m_CacheKey = CacheKey(pText, g_Config.m_TcTranslateOutgoingSource, Job.m_aTarget);
	Job.m_pBackend = CreateTranslateBackend(*Http(), pText, g_Config.m_TcTranslateOutgoingSource, g_Config.m_TcTranslateOutgoingTarget);
	if(!Job.m_pBackend)
	{
		GameClient()->m_Chat.Echo("Invalid translate backend");
		return false;
	}

	m_vJobs.emplace_back(std::move(Job));
	return true;
}
