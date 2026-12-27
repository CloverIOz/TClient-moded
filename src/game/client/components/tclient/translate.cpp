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

static void UrlEncode(const char *pText, char *pOut, size_t Length)
{
	if(Length == 0)
		return;
	size_t OutPos = 0;
	for(const char *p = pText; *p && OutPos < Length - 1; ++p)
	{
		unsigned char c = *(const unsigned char *)p;
		if(isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
		{
			if(OutPos >= Length - 1)
				break;
			pOut[OutPos++] = c;
		}
		else
		{
			if(OutPos + 3 >= Length)
				break;
			snprintf(pOut + OutPos, 4, "%%%02X", c);
			OutPos += 3;
		}
	}
	pOut[OutPos] = '\0';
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
	using ITranslateBackend::ITranslateBackend;
	std::shared_ptr<IHttpRequest> m_pHttpRequest = nullptr;
	virtual bool ParseResponse(CTranslateResponse &Out) = 0;
	virtual bool ParseHttpError() const { return false; }

	void CreateJsonRequest(IHttp &Http, const char *pUrl, const char *pJson)
	{
		auto pJsonPost = HttpPostJson(pUrl, pJson);
		pJsonPost->LogProgress(HTTPLOG::FAILURE);
		pJsonPost->FailOnErrorStatus(false);
		pJsonPost->Timeout(CTimeout{4000, 8000, 500, 5});
		pJsonPost->MaxResponseSize(65536);

		m_pHttpRequest = std::move(pJsonPost);
		Http.Run(m_pHttpRequest);
	}

	// Same as CreateHttpRequest, but POSTs pBody as a
	// application/x-www-form-urlencoded body instead of encoding everything
	// into the URL's query string -- keeps the URL itself short (the fixed
	// CHttpRequest::m_aUrl buffer is 256 bytes, easily exceeded by a long
	// chat message otherwise) and matches what the endpoint actually expects.
	void CreateHttpRequestPost(IHttp &Http, const char *pUrl, const char *pBody)
	{
		auto pPost = HttpGet(pUrl);
		pPost->LogProgress(HTTPLOG::FAILURE);
		pPost->FailOnErrorStatus(false);
		pPost->Timeout(CTimeout{4000, 8000, 500, 5});
		pPost->MaxResponseSize(65536);
		pPost->HeaderString("Content-Type", "application/x-www-form-urlencoded");
		pPost->Post((const unsigned char *)pBody, str_length(pBody));

		m_pHttpRequest = std::move(pPost);
		Http.Run(m_pHttpRequest);
	}

public:
	std::optional<bool> Update(CTranslateResponse &Out) override
	{
		dbg_assert(m_pHttpRequest != nullptr, "m_pHttpRequest is nullptr");
		if(m_pHttpRequest->State() == EHttpState::RUNNING || m_pHttpRequest->State() == EHttpState::QUEUED)
			return std::nullopt;
		if(m_pHttpRequest->State() == EHttpState::ABORTED)
		{
			str_copy(Out.m_Text, "Aborted");
			return false;
		}
		if(m_pHttpRequest->State() != EHttpState::DONE)
		{
			str_copy(Out.m_Text, "Curl error, see console");
			return false;
		}
		if(m_pHttpRequest->StatusCode() != 200 && !ParseHttpError())
		{
			str_format(Out.m_Text, sizeof(Out.m_Text), "Got http code %d", m_pHttpRequest->StatusCode());
			return false;
		}
		return ParseResponse(Out);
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
	bool ParseHttpError() const override { return true; }

public:
	CTranslateBackendLibretranslate(IHttp &Http, const char *pText, const char *pSource, const char *pTargetLang, const char *pName) :
		ITranslateBackendHttp(pName)
	{
		CJsonStringWriter Json = CJsonStringWriter();
		Json.BeginObject();
		Json.WriteAttribute("q");
		Json.WriteStrValue(pText);
		Json.WriteAttribute("source");
		Json.WriteStrValue(pSource);
		Json.WriteAttribute("target");
		Json.WriteStrValue(EncodeTarget(pTargetLang));
		Json.WriteAttribute("format");
		Json.WriteStrValue("text");
		if(g_Config.m_TcTranslateKey[0] != '\0')
		{
			Json.WriteAttribute("api_key");
			Json.WriteStrValue(g_Config.m_TcTranslateKey);
		}
		Json.EndObject();
		CreateJsonRequest(Http, g_Config.m_TcTranslateEndpoint[0] ? g_Config.m_TcTranslateEndpoint : "http://localhost:5000/translate", Json.GetOutputString().c_str());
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
		if(pObj->type != json_array || json_array_length(pObj) < 3)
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

		const json_value *pLanguage = json_array_get(pObj, 2);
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
		ITranslateBackendHttp(pName)
	{
		// Query params go in the POST body, not the URL -- keeps the URL
		// itself short and fixed (see CreateHttpRequestPost) regardless of
		// how long pText is.
		char aBody[4096];
		str_format(aBody, sizeof(aBody), "client=gtx&sl=%s&dt=t&tl=%s&q=", pSource, EncodeTarget(pTargetLang));

		UrlEncode(pText, aBody + strlen(aBody), sizeof(aBody) - strlen(aBody));

		const char *pEndpoint = "https://translate.googleapis.com/translate_a/single";
		CreateHttpRequestPost(Http, pEndpoint, aBody);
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

void CTranslate::OnRender()
{
	bool WaitingForOutgoing = false;
	auto ForEach = [&](CTranslateJob &Job) {
		if(Job.m_IsOutgoing)
		{
			if(WaitingForOutgoing)
				return false;
			const std::optional<bool> Done = Job.m_pBackend->Update(*Job.m_pTranslateResponse);
			if(!Done.has_value())
			{
				WaitingForOutgoing = true;
				return false;
			}
			std::string Result;
			if(*Done)
				Result = ChatStyle(Job.m_pTranslateResponse->m_Text, Job.m_aTarget, Job.m_Casual, Job.m_Strip);
			const char *pStart = str_utf8_skip_whitespaces(Result.c_str());
			if(!*pStart || *pStart == '/' || Result.size() >= MAX_CHAT_LENGTH)
			{
				// Never let translation turn a message into a server command.
				GameClient()->m_Chat.Echo("Перевод недоступен или слишком длинный. Отправлен оригинал.");
				Result = Job.m_aOutgoingOriginalText;
			}
			GameClient()->m_Chat.SendChatQueued(Result.c_str(), Job.m_OutgoingTeam);
			return true;
		}
		if(Job.m_pLine->m_pTranslateResponse != Job.m_pTranslateResponse)
			return true; // Not the same line anymore
		const std::optional<bool> Done = Job.m_pBackend->Update(*Job.m_pTranslateResponse);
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
		// Too many jobs in flight: don't queue another, let the caller send this one untranslated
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

	Job.m_pBackend = CreateTranslateBackend(*Http(), pText, g_Config.m_TcTranslateOutgoingSource, g_Config.m_TcTranslateOutgoingTarget);
	if(!Job.m_pBackend)
	{
		GameClient()->m_Chat.Echo("Invalid translate backend");
		return false;
	}

	m_vJobs.emplace_back(std::move(Job));
	return true;
}
