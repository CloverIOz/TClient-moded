// TClientModed settings for features adapted from BestClient (BestProject, MIT).
#include "menus.h"

#include <base/str.h>
#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <game/client/gameclient.h>
#include <game/client/moded.h>
#include <game/client/ui_scrollregion.h>

#include <algorithm>

void CMenus::RenderBestClient(CUIRect MainView)
{
	static CScrollRegion s_aScroll[3];
	auto &Scroll = s_aScroll[g_Config.m_UiSettingsPage - SETTINGS_BEST_VISUAL];
	CScrollRegionParams Params;
	Params.m_ScrollUnit = 68.0f;
	Params.m_ScrollbarThickness = 14.0f;
	Params.m_ScrollbarMargin = 4.0f;
	Scroll.Begin(&MainView, &Params);
	MainView.VMargin(4.0f, &MainView);
	CUIRect Left, Right, Body, Reset;
	const bool Narrow = MainView.w < 614.0f;
	if(Narrow)
		Left = MainView;
	else
		MainView.VSplitMid(&Left, &Right, 12.0f);
	constexpr float RowHeight = 23.0f;
	auto Card = [&](bool Second, const char *pTitle, int Rows) {
		auto &Column = Second && !Narrow ? Right : Left;
		CUIRect Background, Header;
		Column.HSplitTop(43 + Rows * RowHeight, &Background, &Column);
		Column.HSplitTop(12, nullptr, &Column);
		Scroll.AddRect(Background);
		Background.Draw(ColorRGBA(0.012f, 0.036f, 0.06f, 0.52f), IGraphics::CORNER_ALL, 10.0f);
		Background.VMargin(12.0f, &Body);
		Body.HSplitTop(36.0f, &Header, &Body);
		Ui()->DoLabel(&Header, pTitle, 19.0f, TEXTALIGN_ML);
		Header.VSplitRight(28, nullptr, &Reset);
		Reset.HMargin(8.0f, &Reset);
	};
	auto Row = [&]() {
		CUIRect Rect;
		Body.HSplitTop(RowHeight, &Rect, &Body);
		Rect.HMargin(1.5f, &Rect);
		return Rect;
	};
	auto Tip = [&](const void *pId, const CUIRect &Area, const char *pText) {
		if(g_Config.m_TcModedTips && Ui()->MouseHovered(&Area))
		{
			if(!Ui()->ActiveItem() && !Ui()->IsPopupOpen())
				Ui()->SetHotItem(pId);
			GameClient()->m_Tooltips.DoToolTip(pId, &Area, pText, 270.0f);
		}
	};
	auto Check = [&](int &Value, const char *pText, const char *pTip) {
		CUIRect Rect = Row();
		const bool Change = DoButton_CheckBox(&Value, pText, Value != 0, &Rect);
		if(Change)
			Value = Value ? 0 : 1;
		Tip(&Value, Rect, pTip);
		return Change;
	};
	auto Slider = [&](int &Value, const char *pName, int Min, int Max, const char *pUnit, const char *pTip) {
		CUIRect Rect = Row();
		Ui()->DoScrollbarOption(&Value, &Value, &Rect, pName, Min, Max, &CUi::ms_LinearScrollbarScale, CUi::SCROLLBAR_OPTION_NOCLAMPVALUE, pUnit);
		Tip(&Value, Rect, pTip);
	};
	auto Info = [&](const char *pText) {
		CUIRect Rect = Row();
		SLabelProperties Label;
		Label.SetColor(ColorRGBA(0.71f, 0.85f, 0.92f, 1));
		Ui()->DoLabel(&Rect, pText, 12.0f, TEXTALIGN_ML, Label);
	};
	auto Group = [&](int &Value, CButtonContainer *pIds, const char *const *ppLabels, int Count, int First, const char *pHelp) {
		CUIRect Rect = Row();
		const float Width = Rect.w / Count;
		for(int i = 0; i < Count; ++i)
		{
			CUIRect Button;
			Rect.VSplitLeft(Width, &Button, &Rect);
			Button.VMargin(1, &Button);
			if(DoButton_Menu(&pIds[i], ppLabels[i], Value == First + i, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4))
				Value = First + i;
			Tip(&pIds[i], Button, pHelp);
		}
	};

	if(g_Config.m_UiSettingsPage == SETTINGS_BEST_VISUAL)
	{
		Card(false, "Улучшенный UI", 8);
		static CButtonContainer s_ResetUi;
		if(Ui()->DoButton_FontIcon(&s_ResetUi, FontIcon::ARROW_ROTATE_LEFT, 0, &Reset, BUTTONFLAG_LEFT))
		{
			g_Config.m_BcMenuUiStyle = g_Config.m_BcMenuUiNewCheckbox = g_Config.m_BcMenuUiNewScrollbar = 0;
			g_Config.m_BcMenuUiNewTabOption = g_Config.m_BcMenuUiTabSide = g_Config.m_BcMenuUiNewColorPicker = 0;
			g_Config.m_BcMenuUiBetterFont = g_Config.m_TcModedTips = 0;
		}
		Tip(&s_ResetUi, Reset, "Вернуть стандартный вид интерфейса и отключить дополнительные подсказки.");
		Check(g_Config.m_BcMenuUiStyle, "Включить улучшенный UI", "Включает выбранные ниже изменения интерфейса. Снятие галочки возвращает обычный вид.");
		Check(g_Config.m_BcMenuUiNewCheckbox, "Улучшенный чекбокс", "Отмечает включённую настройку светлой заливкой вместо крестика.");
		Check(g_Config.m_BcMenuUiNewScrollbar, "Улучшенный скроллбар", "Выводит значение прямо на заполненной полосе и делает прокрутку компактнее.");
		Check(g_Config.m_BcMenuUiNewTabOption, "Улучшенные вкладки", "Скругляет вкладки настроек и разрешает перенести их на другую сторону.");
		static CButtonContainer s_aSides[2];
		static const char *s_apSides[] = {"Слева", "Справа"};
		Group(g_Config.m_BcMenuUiTabSide, s_aSides, s_apSides, 2, 0, "Сторона панели настроек при включённых улучшенных вкладках.");
		Check(g_Config.m_BcMenuUiNewColorPicker, "Улучшенный выбор цвета", "Расширяет палитру для более точного выбора оттенка и насыщенности.");
		Check(g_Config.m_BcMenuUiBetterFont, "Улучшенный шрифт", "Использует Inter SemiBold. При отключении возвращается выбранный шрифт TClient.");
		Check(g_Config.m_TcModedTips, "Подсказки у курсора", "Показывает пояснения при наведении на настройки во всех разделах клиента.");

		Card(true, "Удобства визуала", 16);
		Check(g_Config.m_TcSharedGunpacks, "Общие ганпаки", "Показывает оружие других игроков и отправляет на shared.bestclient.fun твой скин оружия, ники и адрес сервера.");
		Info("Обмен передаёт ники, адрес сервера и скин на shared.bestclient.fun");
		Check(g_Config.m_TcSkipMotd, "Пропускать MotD", "Скрывает приветственное окно сервера при подключении.");
		Check(g_Config.m_TcServerMapPreview, "Превью карты в списке серверов", "Выбери сервер для просмотра карты. Если её нет на диске, клиент может скачать её с сервера карт.");
		Check(g_Config.m_TcShowTeeCoords, "Координаты над игроками", "Показывает горизонтальную координату каждого персонажа.");
		{
			CUIRect Rect = Row(), Picker;
			Rect.VSplitRight(36.0f, &Rect, &Picker);
			auto &Value = g_Config.m_TcShowRealHitbox;
			if(DoButton_CheckBox(&Value, "Реальный хитбокс", Value, &Rect))
				Value ^= 1;
			Tip(&Value, Rect, "Показывает точкой центр реального хитбокса твоего персонажа.");
			DoButton_ColorPicker(&Picker, &g_Config.m_TcShowRealHitboxColor, true);
			Tip(&g_Config.m_TcShowRealHitboxColor, Picker, "Цвет и прозрачность точки хитбокса.");
		}
		Check(g_Config.m_TcShowhudDummyCoordIndicator, "Индикатор игрока снизу", "Показывает, когда под тобой находится другой игрок на той же вертикали.");
		Check(g_Config.m_TcShowCorrectCheckpoint, "Текущий чекпоинт в HUD", "Показывает текущий контрольный телепорт в информации о движении.");
		Check(g_Config.m_TcShowPointsInTab, "Показывать очки в Tab", "Запрашивает очки по нику у сервиса соответствующей сети DDNet, E-Gores или Legit.");
		Check(g_Config.m_TcScoreboardFriendMark, "Значок друга в таблице", "Отмечает друзей сердечком в списке игроков.");
		Check(g_Config.m_TcShowSpectatorNames, "Ники наблюдателей", "Показывает доступные имена наблюдателей рядом с их счётчиком.");
		Check(g_Config.m_TcShowVotePercentage, "Процент голосов", "Показывает долю голосов за и против при голосовании.");
		Check(g_Config.m_TcDisplayMaxFps, "Максимальный FPS", "Отображает пиковое значение в счётчике FPS. Сначала включи сам счётчик.");
		Slider(g_Config.m_TcWheelScale, "Колесо биндов и эмоций", 50, 100, "%", "Размер радиальных меню биндов и эмоций.");
		Slider(g_Config.m_TcScoreboardScale, "Таблица игроков", 50, 100, "%", "Изменяет масштаб таблицы по Tab независимо от меню.");
		Slider(g_Config.m_UiScale, "Масштаб UI", 50, 110, "%", "Масштаб интерфейса. Значение 100% соответствует обычному размеру.");

		Card(false, "Анимации", 15);
		static CButtonContainer s_ResetAnimations;
		if(Ui()->DoButton_FontIcon(&s_ResetAnimations, FontIcon::ARROW_ROTATE_LEFT, 0, &Reset, BUTTONFLAG_LEFT))
		{
			g_Config.m_TcAnimations = g_Config.m_TcAnimSettings = g_Config.m_TcAnimStart = 0;
			g_Config.m_TcAnimChatOpen = g_Config.m_TcAnimChatMessage = g_Config.m_TcAnimChatTyping = 0;
			g_Config.m_TcAnimScoreboard = g_Config.m_TcAnimKillfeed = 0;
			g_Config.m_TcAnimSettingsMs = DefaultConfig::TcAnimSettingsMs;
			g_Config.m_TcAnimChatOpenMs = DefaultConfig::TcAnimChatOpenMs;
			g_Config.m_TcAnimChatMessageMs = DefaultConfig::TcAnimChatMessageMs;
			g_Config.m_TcAnimChatTypingMs = DefaultConfig::TcAnimChatTypingMs;
			g_Config.m_TcAnimScoreboardMs = DefaultConfig::TcAnimScoreboardMs;
			g_Config.m_TcAnimKillfeedMs = DefaultConfig::TcAnimKillfeedMs;
			g_Config.m_TcAnimStartSpeed = DefaultConfig::TcAnimStartSpeed;
		}
		Tip(&s_ResetAnimations, Reset, "Отключить анимации и вернуть стандартную длительность.");
		Check(g_Config.m_TcAnimations, "Включить анимации", "Общий переключатель эффектов ниже. У каждой анимации есть отдельная настройка.");
		auto Effect = [&](int &Enabled, int &Duration, const char *pName, const char *pTip) {
			Check(Enabled, pName, pTip);
			Slider(Duration, "Длительность", 30, 1000, " мс", "Время перехода в миллисекундах. Меньше означает быстрее.");
		};
		Effect(g_Config.m_TcAnimSettings, g_Config.m_TcAnimSettingsMs, "Настройки и кнопки", "Плавное переключение разделов, нажатие кнопок и заливка чекбоксов во всём меню.");
		Effect(g_Config.m_TcAnimChatMessage, g_Config.m_TcAnimChatMessageMs, "Входящие сообщения", "Плавное появление новых сообщений чата.");
		Effect(g_Config.m_TcAnimChatOpen, g_Config.m_TcAnimChatOpenMs, "Открытие чата", "Плавно поднимает поле ввода при открытии.");
		Effect(g_Config.m_TcAnimChatTyping, g_Config.m_TcAnimChatTypingMs, "Печать в чате", "Смягчает появление символов без задержки самого ввода.");
		Effect(g_Config.m_TcAnimKillfeed, g_Config.m_TcAnimKillfeedMs, "Лента событий", "Сообщения об убийствах и финишах выезжают справа.");
		Effect(g_Config.m_TcAnimScoreboard, g_Config.m_TcAnimScoreboardMs, "Открытие Tab", "Плавно раскрывает таблицу игроков.");
		Check(g_Config.m_TcAnimStart, "Главное меню", "Анимирует наведение и переход между главным меню и страницами клиента.");
		Slider(g_Config.m_TcAnimStartSpeed, "Скорость меню", 1, 50, "", "Скорость реакции кнопок главного меню на наведение.");
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_BEST_GAMEPLAY)
	{
		Card(false, "Инпуты", 14);
		static int s_Mode = BC_INPUTS_FAST;
		if(g_Config.m_BcInputs)
			s_Mode = g_Config.m_BcInputs;
		if(Check(g_Config.m_BcInputs, "Включить инпуты", "Меняет локальное предсказание движений. Сервер продолжает считать физику по правилам DDNet.") && g_Config.m_BcInputs)
			g_Config.m_BcInputs = s_Mode;
		static CButtonContainer s_aModes[11];
		static const char *s_apModes[] = {"Фаст", "Бест", "Сайко", "Дельта", "F", "Клауд", "Meow", "Снег", "Далее", "Nova", "Astra"};
		static const char *s_apTips[] = {
			"Фаст применяет ввод перед следующим тиком. Смещение задаётся в миллисекундах.",
			"Бест позволяет настроить сглаживание, компенсацию задержки и интерполяцию.",
			"Сайко использует собственную обработку предсказания и ввода второго персонажа.",
			"Дельта учитывает изменение ввода между тиками.",
			"F позволяет задавать смещение с точностью до тысячной тика.",
			"Клауд рассчитывает смещение своего игрока и остальных отдельно.",
			"Meow даёт точную настройку долей тика при предсказании.",
			"Снег позволяет установить отдельное смещение на время хука.",
			"Далее использует собственную историю ввода и предсказанных позиций.",
			"Nova позволяет использовать систему предсказания NovaClient.",
			"Astra сглаживает небольшие поправки позиции после обновлений сервера. Ввод и физика остаются прежними."};
		for(int Start : {0, 6})
		{
			CUIRect Bar = Row();
			const float Width = Bar.w / (Start == 0 ? 6 : 5);
			for(int i = Start; i < (Start == 0 ? 6 : 11); ++i)
			{
				CUIRect Button;
				Bar.VSplitLeft(Width, &Button, &Bar);
				Button.VMargin(1, &Button);
				if(DoButton_Menu(&s_aModes[i], s_apModes[i], s_Mode == i + 1, &Button, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4))
				{
					s_Mode = i + 1;
					if(g_Config.m_BcInputs)
						g_Config.m_BcInputs = s_Mode;
				}
				Tip(&s_aModes[i], Button, s_apTips[i]);
			}
		}
		Info(g_Config.m_BcInputs ? "Предсказание включено" : "Профиль можно настроить до включения");
		struct SMode
		{
			int *m_pAmount;
			int *m_pOthers;
			int m_Scale;
		};
#define PROFILE(Name, Scale) {&g_Config.m_##Name##InputAmount, &g_Config.m_##Name##InputOthers, Scale}
		const SMode aModes[] = {
			PROFILE(TcFast, 1), PROFILE(BcBest, 100), PROFILE(BcSaiko, 100), PROFILE(BcDelta, 100),
			PROFILE(BcF, 1000), PROFILE(BcCloud, 100), PROFILE(BcMeow, 1000000), PROFILE(BcSnow, 100),
			PROFILE(BcNext, 100), PROFILE(BcNova, 100), PROFILE(BcAstra, 1)};
#undef PROFILE
		const auto &Mode = aModes[s_Mode - 1];
		if(Mode.m_Scale == 1)
			Slider(*Mode.m_pAmount, "Смещение", 1, 40, " мс", "На сколько миллисекунд вперёд показывать движение.");
		else
		{
			CUIRect Label = Row(), Bar;
			Label.VSplitMid(&Label, &Bar, 8);
			char aValue[96];
			str_format(aValue, sizeof(aValue), "Смещение  %.*f т.", Mode.m_Scale == 100 ? 2 : Mode.m_Scale == 1000 ? 3 : 6, (double)*Mode.m_pAmount / Mode.m_Scale);
			Ui()->DoLabel(&Label, aValue, 13, TEXTALIGN_ML);
			const int Max = Mode.m_Scale * (s_Mode == BC_INPUTS_BEST ? 10 : 5);
			const float Value = Ui()->DoScrollbarH(Mode.m_pAmount, &Bar, (float)*Mode.m_pAmount / Max);
			*Mode.m_pAmount = round_to_int(Value * Max);
			Tip(Mode.m_pAmount, Bar, "Смещение предсказания в игровых тиках. Один тик равен 20 мс.");
		}
		Check(*Mode.m_pOthers, "Инпут других игроков", "Применяет выбранное предсказание и к отображению других игроков.");
		if(s_Mode == BC_INPUTS_BEST)
		{
			Slider(g_Config.m_BcBestInputSmoothing, "Сглаживание", 0, 100, "%", "Уменьшает резкость предсказанного движения.");
			Slider(g_Config.m_BcBestInputLatencyComp, "Компенсация", 0, 50, "%", "Увеличивает смещение с учётом задержки.");
			static const char *s_apInterp[] = {"Линейная", "Кубическая", "Плавная"};
			static CButtonContainer s_aInterp[3];
			Group(g_Config.m_BcBestInputInterpolation, s_aInterp, s_apInterp, 3, 1, "Способ интерполяции между соседними позициями персонажа.");
		}
		else if(s_Mode == BC_INPUTS_SNOW)
		{
			Check(g_Config.m_BcSnowInputHookAmountEnabled, "Отдельное смещение хука", "Применяет другое смещение при удержании хука.");
			Slider(g_Config.m_BcSnowInputHookAmount, "Хук", 1, 100, " мс", "Смещение на время удержания хука.");
		}
		else if(s_Mode == BC_INPUTS_NOVA)
			Check(g_Config.m_BcNovaInputPredictionSystem, "Предсказание NovaClient", "Использует алгоритм предсказания движения из NovaClient.");
		else if(s_Mode == BC_INPUTS_ASTRA)
			Slider(g_Config.m_BcAstraInputStability, "Стабилизация", 0, 100, "%", "Сглаживает небольшие поправки позиции. При нуле поправки видны сразу.");
		Check(g_Config.m_ClSubTickAiming, "Сабтик аиминг", "Запоминает направление в момент нажатия хука или выстрела.");
		if(!g_Config.m_ClSubTickAiming)
			Check(g_Config.m_TcFastInputRepredictHook, "Пересчёт хука", "Повторно предсказывает хук при изменении направления.");
		Check(g_Config.m_BcAutoMargin, "Автомаргин", "Настраивает запас предсказания при изменении пинга.");
		Check(g_Config.m_BcInputDebounce, "Инпут дебаунс", "Сохраняет нажатия короче игрового тика. Применяется на E-Gores.");
		Info("Инпут дебаунс работает только на E-Gores");

		Card(true, "Оптимизатор", 12);
		Check(g_Config.m_BcOptimizer, "Включить оптимизатор", "Применяет выбранные ограничения рендера без изменения физики.");
		Check(g_Config.m_BcOptimizerDisableParticles, "Отключить все частицы", "Прекращает создание и отрисовку частиц, включая взрывы и следы.");
		Check(g_Config.m_BcOptimizerDisableQuads, "Отключить квады карты", "Пропускает слои с декоративными изображениями. Часть оформления карты исчезнет.");
		Check(g_Config.m_BcOptimizerDisableHighDetail, "Отключить высокую детализацию", "Пропускает детальные слои, сохраняя исходную настройку графики.");
		Check(g_Config.m_BcOptimizerFpsFog, "FPS-туман", "Скрывает объекты за пределами заданной области камеры. Дальние игроки могут стать невидимыми.");
		static CButtonContainer s_aFog[2];
		static const char *s_apFog[] = {"По радиусу", "По масштабу"};
		Group(g_Config.m_BcOptimizerFpsFogMode, s_aFog, s_apFog, 2, 0, "Фиксированный радиус в тайлах или доля видимой области экрана.");
		if(g_Config.m_BcOptimizerFpsFogMode)
			Slider(g_Config.m_BcOptimizerFpsFogZoomPercent, "Область", 10, 120, "%", "Доля текущего поля зрения, в которой сохраняется отрисовка.");
		else
			Slider(g_Config.m_BcOptimizerFpsFogRadiusTiles, "Радиус", 5, 300, " т.", "Расстояние от камеры в тайлах по каждой оси.");
		Check(g_Config.m_BcOptimizerFpsFogRenderRect, "Показать границу", "Обводит область FPS-тумана для настройки радиуса.");
		Check(g_Config.m_BcOptimizerFpsFogCullMapTiles, "Ограничить тайлы карты", "Ограничивает также отрисовку тайлов на поддерживаемом рендерере.");
		Check(g_Config.m_TcFxBudget, "Адаптивные частицы", "При просадках FPS уменьшает число новых эффектов. Для работы оставь частицы включёнными.");
		Slider(g_Config.m_TcFxTarget, "Целевой FPS", 30, 500, "", "Ориентир для адаптивных частиц. Частота кадров не ограничивается.");
		Info("Ограничения рендера могут скрывать детали карты.");

		Card(true, "Производительность", 2);
		Check(g_Config.m_BcHighProcessPriority, "Высокий приоритет DDNet", "Windows выделяет клиенту больше процессорного времени при нагрузке. Другие программы могут замедлиться.");
		Check(g_Config.m_BcDiscordNormalProcessPriority, "Понизить приоритет Discord", "Возвращает повышенный приоритет Discord к обычному, пока функция включена. Проверка раз в 30 секунд.");
	}
	else
	{
		Card(false, "Роллбэк демо", 4);
		if(Check(g_Config.m_ClReplays, "Включить запись роллбэк демо", "Записывает последние секунды игры. Нажми назначенную клавишу, чтобы сохранить запись в demos/rollback.") && Client()->State() == IClient::STATE_ONLINE)
			Client()->DemoRecorder_UpdateReplayRecorder();
		Slider(g_Config.m_ClReplayLength, "Длина роллбэка", 10, 300, " с", "Сколько секунд сохранить перед нажатием клавиши.");
		static CButtonContainer s_Reader, s_Clear;
		CUIRect Bind = Row();
		CUIRect Reader = Bind;
		DoLine_KeyReader(Reader, s_Reader, s_Clear, "Бинд роллбэка", "BC_save_rollback");
		Tip(&s_Reader, Bind, "Нажми здесь и выбери кнопку для сохранения фрагмента.");
		Info("Записи сохраняются в demos/rollback");
	}
	Scroll.End();
}
