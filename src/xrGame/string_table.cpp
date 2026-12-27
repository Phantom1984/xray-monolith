#include "stdafx.h"
#include "string_table.h"

#include "ui/xrUIXmlParser.h"
#include "xr_level_controller.h"
#include "..\..\xrEngine\x_ray.h"
#include "MainMenu.h"
#include "UIGameCustom.h"
#include <regex>

STRING_TABLE_DATA* CStringTable::pData = NULL;
BOOL CStringTable::m_bWriteErrorsToLog = FALSE;

CStringTable::CStringTable()
{
	Init();
}

void CStringTable::Destroy()
{
	xr_delete(pData);
}

void CStringTable::rescan()
{
	if (NULL != pData) return;
	Destroy();
	Init();
}

STRING_TABLE_DATA* CStringTable::getPData()
{
	return pData;
}

extern void refresh_npc_names();

// demonized: use english text if locale text string is missing
BOOL use_english_text_for_missing_translations = TRUE;
void CStringTable::Init()
{
	if (NULL != pData) return;

	pData = xr_new<STRING_TABLE_DATA>();

	//имя языка, если не задано (NULL), то первый <text> в <string> в XML
	pData->m_sLanguage = READ_IF_EXISTS(pSettings, r_string, "string_table", "language", "eng");

	// demonized: parse english files first, then they will be replaced by current locale
	if (use_english_text_for_missing_translations && xr_strcmp(pData->m_sLanguage, "eng") != 0) {
		FS_FileSet fset;
		string_path files_mask;
		xr_sprintf(files_mask, "text\\%s\\*.xml", "eng");
		FS.file_list(fset, "$game_config$", FS_ListFiles, files_mask);
		FS_FileSetIt fit = fset.begin();
		FS_FileSetIt fit_e = fset.end();

		for (; fit != fit_e; ++fit)
		{
			string_path fn, ext;
			_splitpath((*fit).name.c_str(), 0, 0, fn, ext);
			xr_strcat(fn, ext);

			Load(fn, "eng");
		}
	}

	//---
	FS_FileSet fset;
	string_path files_mask;
	xr_sprintf(files_mask, "text\\%s\\*.xml", pData->m_sLanguage.c_str());
	FS.file_list(fset, "$game_config$", FS_ListFiles, files_mask);
	FS_FileSetIt fit = fset.begin();
	FS_FileSetIt fit_e = fset.end();

	for (; fit != fit_e; ++fit)
	{
		string_path fn, ext;
		_splitpath((*fit).name.c_str(), 0, 0, fn, ext);
		xr_strcat(fn, ext);

		Load(fn);
	}
#ifdef DEBUG
	Msg("StringTable: loaded %d files", fset.size());
#endif // #ifdef DEBUG
	//---
	const bool chs = !xr_strcmp(pData->m_sLanguage, "chs");
	const auto recoilText = [chs](LPCSTR key, LPCSTR en, LPCSTR zh) {
		const STRING_VALUE value(chs ? zh : en);
		pData->m_StringTable.emplace(STRING_ID(key), value);
		// 部分菜单使用完整分组路径作为翻译键。
		if (strncmp(key, "ui_mm_g_recoil_", 15) == 0)
		{
			string128 path;
			xr_sprintf(path, "ui_mm_gameplay_xr_recoil_%s", key + 6);
			pData->m_StringTable.emplace(STRING_ID(path), value);
		}
	};
	recoilText("ui_mm_menu_xr_recoil", "Recoil", u8"后坐力");
	recoilText("ui_mm_g_recoil_procedural", "Procedural recoil", u8"程序化后坐力");
	recoilText("ui_mm_g_recoil_procedural_desc", "Replaces the GBOOBS shooting effect when enabled.", u8"开启时使用引擎后坐力，避免叠加 GBOOBS 开火镜头效果。");
	recoilText("ui_mm_g_recoil_v2_gain", "Impact multiplier", u8"冲击强度倍率");
	recoilText("ui_mm_g_recoil_v2_max_peak", "Maximum Vertical Kick (deg)", u8"单发垂直冲击上限（度）");
	recoilText("ui_mm_g_recoil_v2_max_peak_desc", "Limits vertical kick per shot, not cumulative climb.", u8"限制每发的垂直冲击，不限制连射累计上抬。");
	recoilText("ui_mm_g_recoil_v2_keep", "Residual fraction", u8"基础残留比例");
	recoilText("ui_mm_g_recoil_v2_rise", "Rise time (ms)", u8"上升时间（毫秒）");
	recoilText("ui_mm_g_recoil_v2_brake", "Braking fraction", u8"峰前减速占比");
	recoilText("ui_mm_g_recoil_v2_fall", "Return time (ms)", u8"平滑回拉时间（毫秒）");
	recoilText("ui_mm_g_recoil_v2_capacity", "Shared return limit", u8"共享回拉上限");
	recoilText("ui_mm_g_recoil_v2_roll", "Camera roll multiplier", u8"镜头倾斜倍率");
	recoilText("ui_mm_g_recoil_horz_drift", "Horizontal drift", u8"水平漂移强度");
	recoilText("ui_mm_g_recoil_punch_frac", "Instant punch fraction", u8"瞬时冲击比例");
	recoilText("ui_mm_g_recoil_punch_frac_desc", "Balances punch and drift for all fire modes. Higher values reduce coupled horizontal drift.", u8"影响所有射击模式。水平后坐力未解耦时，比例越高，水平漂移越小。");
	recoilText("ui_mm_g_recoil_semi_memory", "Semi-auto memory (ms)", u8"半自动水平记忆时间（毫秒）");
	recoilText("ui_mm_g_recoil_semi_memory_desc", "Higher values slow the decay of horizontal recoil between taps. Set to 0 to disable buildup.", u8"数值越大，点射间的水平强度衰减越慢。设为 0 关闭累计。");
	recoilText("ui_mm_g_recoil_semi_stack", "Semi-auto buildup limit", u8"半自动水平累计上限");
	recoilText("ui_mm_g_recoil_semi_stack_desc", "Caps buildup before extra gain, relative to the current shot. Set to 1 to disable buildup.", u8"限制额外增益生效前的累计倍率，以本发基础强度为准。设为 1 关闭累计。");
	recoilText("ui_mm_g_recoil_semi_gain", "Semi-auto extra gain", u8"半自动水平额外强度");
	recoilText("ui_mm_g_recoil_semi_gain_desc", "Amplifies only the horizontal recoil carried over from earlier shots. Does not affect the first shot.", u8"只放大连续点射时继承的水平强度，不影响首发。设为 1 不额外放大。");
	recoilText("ui_mm_g_recoil_v2_guard_horz", "Guard: horizontal multiplier", u8"异常水平保护倍率");
	recoilText("ui_mm_g_recoil_v2_guard_horz_desc", "Fraction of horizontal drift retained under full semi-auto protection. 0.2 retains 20%.", u8"单发模式下完全触发异常保护时保留的水平漂移比例。0.2 表示保留 20%。");
	recoilText("ui_mm_g_recoil_v2_guard_keep", "Guard: vertical retention", u8"异常垂直保留比例");
	recoilText("ui_mm_g_recoil_v2_guard_keep_desc", "Vertical kick retained after recovery under full semi-auto protection. 0.4 retains 40%.", u8"单发模式下完全触发异常保护时，垂直冲击回落后保留的比例。0.4 表示保留 40%。");
	recoilText("ui_mm_g_recoil_debug", "Recoil logging", u8"后坐力调试日志");
	ReparseKeyBindings();

	//Discord
	snprintf(discord_strings.mainmenu, 128, xr_ToUTF8(*CStringTable().translate("st_main_menu")));
	snprintf(discord_strings.paused, 128, xr_ToUTF8(*CStringTable().translate("st_pause_menu")));
	snprintf(discord_strings.loading, 128, xr_ToUTF8(*CStringTable().translate("st_loading")));
	snprintf(discord_strings.health, 128, xr_ToUTF8(*CStringTable().translate("st_ui_health_sensor")));
	snprintf(discord_strings.dead, 128, xr_ToUTF8(*CStringTable().translate("st_player_dead")));
	snprintf(discord_strings.livesleft, 128, xr_ToUTF8(*CStringTable().translate("st_hardcore_lives_left")));
	snprintf(discord_strings.livesleftsingle, 128, xr_ToUTF8(*CStringTable().translate("st_hardcore_lives_left_single")));
	snprintf(discord_strings.livespossessed, 128, xr_ToUTF8(*CStringTable().translate("st_azazel_lives_possessed")));
	snprintf(discord_strings.livespossessedsingle, 128, xr_ToUTF8(*CStringTable().translate("st_azazel_lives_possessed_single")));
	snprintf(discord_strings.godmode, 128, xr_ToUTF8(*CStringTable().translate("st_godmode")));

	discord_gameinfo.ex_update = true;
}

void CStringTable::Load(LPCSTR xml_file_full, LPCSTR lang_in)
{
	LPCSTR lang = lang_in ? lang_in : pData->m_sLanguage.c_str();
	CUIXml uiXml;
	string_path _s;
	strconcat(sizeof(_s), _s, "text\\", lang);

	uiXml.Load(CONFIG_PATH, _s, xml_file_full);

	//общий список всех записей таблицы в файле
	int string_num = uiXml.GetNodesNum(uiXml.GetRoot(), "string");

	//walk the string nodes once instead of searching node i from the first child every time
	XML_NODE* string_node = NULL;
	for (int i = 0; i < string_num; ++i)
	{
		string_node = i ? string_node->NextSibling("string") : uiXml.GetRoot()->FirstChild("string");
		LPCSTR string_name = uiXml.ReadAttrib(string_node, "id", NULL);

		VERIFY3(pData->m_StringTable.find(string_name) == pData->m_StringTable.end(), "duplicate string table id",
		        string_name);

		LPCSTR string_text = uiXml.Read(string_node->FirstChild("text"), NULL);

		if (m_bWriteErrorsToLog && string_text)
			Msg("[string table] '%s' no translation in '%s'", string_name, lang);

		R_ASSERT3(string_text, "string table entry does not have a text", string_name);

		STRING_VALUE str_val = ParseLine(string_text, string_name, true);

		pData->m_StringTable[string_name] = str_val;
	}
}

void CStringTable::ReparseKeyBindings()
{
	if (!pData) return;
	STRING_TABLE_MAP_IT it = pData->m_string_key_binding.begin();
	STRING_TABLE_MAP_IT it_e = pData->m_string_key_binding.end();

	for (; it != it_e; ++it)
	{
		pData->m_StringTable[it->first] = ParseLine(*it->second, *it->first, false);
	}
}

void CStringTable::ReloadLanguage()
{
	if (0 == xr_strcmp(READ_IF_EXISTS(pSettings, r_string, "string_table", "language", "eng"), *(pData->m_sLanguage)))
		return;

	//reload language
	Destroy();
	Init();

	//reload language in menu
	if (MainMenu()->IsActive())
	{
		MainMenu()->Activate(FALSE);
		MainMenu()->Activate(TRUE);
	}

	if (!g_pGameLevel)
		return;

	//refresh npc names
	refresh_npc_names();

	//reload language in other UIs
	g_hud->OnScreenResolutionChanged();
}

STRING_VALUE CStringTable::ParseLine(LPCSTR str, LPCSTR skey, bool bFirst)
{
	//	LPCSTR str = "1 $$action_left$$ 2 $$action_right$$ 3 $$action_left$$ 4";
	xr_string res;
	int k = 0;
	const char* b;
#define ACTION_STR "$$ACTION_"

	//.	int LEN				= (int)xr_strlen(ACTION_STR);
#define LEN			9

	string256 buff;
	string256 srcbuff;
	bool b_hit = false;

	while ((b = strstr(str + k,ACTION_STR)) != 0)
	{
		buff[0] = 0;
		srcbuff[0] = 0;
		res.append(str + k, b - str - k);
		const char* e = strstr(b + LEN, "$$");

		int len = (int)(e - b - LEN);

		strncpy_s(srcbuff, b + LEN, len);
		srcbuff[len] = 0;
		GetActionAllBinding(srcbuff, buff, sizeof(buff));
		res.append(buff, xr_strlen(buff));

		k = (int)(b - str);
		k += len;
		k += LEN;
		k += 2;
		b_hit = true;
	};

	if (k < (int)xr_strlen(str))
	{
		res.append(str + k);
	}

	if (b_hit && bFirst) pData->m_string_key_binding[skey] = str;

	if (Core.april1)
	{
		res = std::regex_replace(res, std::regex("Anomal"), "Amomaw");
		res = std::regex_replace(res, std::regex("anomal"), "amomaw");
	}
	return STRING_VALUE(res.c_str());
}

STRING_VALUE CStringTable::translate(const STRING_ID& str_id) const
{
	VERIFY(pData);

	if (pData->m_StringTable.find(str_id) != pData->m_StringTable.end())
		return pData->m_StringTable[str_id];
	else
		return str_id;
}
