// EffectorShot.cpp: implementation of the CCameraShotEffector class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "EffectorShot.h"
#include "Weapon.h"

//-----------------------------------------------------------------------------
// Weapon shot effector
//-----------------------------------------------------------------------------

// calculate horz recoil independently of vert recoil
BOOL g_decouple_horz_recoil = FALSE;

//-----------------------------------------------------------------------------
// 程序化后坐力（CoD / Insurgency 风格）
// 同时注册为控制台命令，可以进游戏边打边调，不需要反复重编译
//-----------------------------------------------------------------------------
BOOL g_recoil_debug = FALSE; // V1.4：只记录玩家实射和有限的停火采样
BOOL g_recoil_procedural = TRUE; // 1 = 新算法（弹簧 + 平滑抬升），0 = 旧算法
float g_recoil_punch_frac = 0.34f; // 瞬时冲击占每发后坐力的比例
float g_recoil_spring_hz = 2.5f; // 弹簧固有频率（Hz），越大回弹越快
BOOL g_recoil_auto_recover = FALSE; // 1 = 停火后自动回正（默认关闭）
float g_recoil_aim_smooth = 0.04f; // 瞄准偏移平滑时间（秒），越大越柔和
float g_recoil_recover_frac = 0.70f; // 停火后恢复的瞄准后坐力比例
float g_recoil_recover_delay = 0.25f; // 停火后开始恢复的延迟（秒）
float g_recoil_recover_time = 0.35f; // 恢复时间（秒，约 95% 在此时间内完成）
float g_recoil_single_gain = 1.62f;
float g_recoil_semi_memory = 1000.f, g_recoil_semi_stack = 8.f, g_recoil_semi_gain = 8.f;
float g_recoil_v2_roll = 6.f;
float g_recoil_v2_max_peak = 5.5f;
float g_recoil_v2_gain = 2.5f, g_recoil_v2_keep = 0.10f;
float g_recoil_v2_guard_horz = 0.2f, g_recoil_v2_guard_keep = 0.4f;
float g_recoil_v2_rise = 60.34f, g_recoil_v2_brake = 0.25f;
float g_recoil_v2_fall = 200.f, g_recoil_v2_capacity = 1.2f;
float g_recoil_weapon_contrast = 0.76f;
float g_recoil_burst_speed = 3.f; // 玩家连射净上抬倍率
float g_recoil_burst_elastic = 0.25f; // 每发额外蓄积的弹性比例
float g_recoil_burst_elastic_max = 3.0f; // 连射弹性上限（度）
float g_recoil_burst_release = 0.18f; // 停火释放时间（秒，约释放 95%）
float g_recoil_horz_drift = 2.f; // 水平漂移强度（相对 cam_step_angle_horz）

// 临界阻尼弹簧的解析解：任意帧率（含卡顿）下都稳定，不会发散或抖振
static void recoil_spring_step(float& pos, float& vel, float omega, float dt)
{
	const float e = expf(-omega * dt);
	const float c = vel + omega * pos;
	pos = (pos + c * dt) * e;
	vel = (vel - c * omega * dt) * e;
	if (_abs(pos) < 1e-5f && _abs(vel) < 1e-4f)
	{
		pos = 0.0f;
		vel = 0.0f;
	}
}

CWeaponShotEffector::CWeaponShotEffector()
	: m_punch_vert(0.0f)
	, m_punch_horz(0.0f)
	, m_punch_vert_vel(0.0f)
	, m_punch_horz_vel(0.0f)
	, m_horz_target(0.0f)
	, m_aim_vert(0.0f)
	, m_aim_horz(0.0f)
	, m_out_vert(0.0f)
	, m_out_horz(0.0f)
	, m_last_shot_time(0)
	, m_recovering(false)
	, m_recover_floor_vert(0.0f)
	, m_recover_floor_horz(0.0f)
	, m_spring_omega(2.0f * PI * 8.0f)
	, m_recover_tau(0.12f)
	, m_recover_delay(0.25f)
	, m_recover_frac(0.70f)
	, m_punch_frac(0.55f)
{
	Reset();
	//	m_first_shot_pos = 0.0f;
}

void CWeaponShotEffector::Initialize(const CameraRecoil& cam_recoil)
{
	m_cam_recoil.Clone(cam_recoil);
	Reset();
	UpdateDerivedParams();
}

void CWeaponShotEffector::UpdateCameraRecoil(const CameraRecoil& cam_recoil)
{
	m_cam_recoil.Clone(cam_recoil);
	UpdateDerivedParams();
}

void CWeaponShotEffector::Reset()
{
	m_angle_vert = 0.0f;
	m_angle_horz = 0.0f;

	m_prev_angle_vert = 0.0f;
	m_prev_angle_horz = 0.0f;

	m_delta_vert = 0.0f;
	m_delta_horz = 0.0f;

	m_LastSeed = 0;
	m_shot_numer = 0;
	m_single_shot = false;
	m_first_shot = false;
	m_actived = false;
	m_shot_end = true;

	// —— 程序化后坐力状态 ——
	m_punch_vert = 0.0f;
	m_punch_horz = 0.0f;
	m_punch_vert_vel = 0.0f;
	m_punch_horz_vel = 0.0f;
	m_horz_target = 0.0f;
	m_aim_vert = 0.0f;
	m_aim_horz = 0.0f;
	m_pulse = {};
	m_settled = 0.f;
	m_out_vert = 0.0f;
	m_out_horz = 0.0f;
	m_player_camera = false;
	m_camera_delta_pending = false;
	m_out_elastic = m_delta_elastic = m_visible_elastic = m_manual_credit = 0.0f;
	m_burst_target = m_burst_elastic = m_horz_reference = 0.0f;
	m_burst_rate = m_burst_interval = m_burst_drift = 0.0f;
	m_releasing = false;
	m_tail_decay = 0.0f;
	m_release_samples = 0;
	m_burst_velocity = m_last_output_rate = 0.0f;
	m_debug_section = (LPCSTR)nullptr;
	m_semi_reference = 0.f;
	m_semi_hip = false;
	m_last_shot_time = 0;
	m_recovering = false;
	m_reference_floor = 0.0f;
	m_recover_floor_vert = 0.0f;
	m_recover_floor_horz = 0.0f;

	// 构造阶段先给一组安全默认值，Initialize 时会按武器参数重新换算
	if (fis_zero(m_spring_omega))
		m_spring_omega = 2.0f * PI * 8.0f;
	if (fis_zero(m_recover_tau))
		m_recover_tau = 0.12f;
	if (fis_zero(m_recover_delay))
		m_recover_delay = 0.25f;
	m_recover_frac = (m_recover_frac > 0.0f) ? m_recover_frac : 0.70f;
	m_punch_frac = (m_punch_frac > 0.0f) ? m_punch_frac : 0.55f;
}

// Shot2 也可独立调用；仅在当前 Shot 调用期间传递含配件和弹药的基础角。
struct RecoilAngles { float base, increment, period, ads_base, ads_frac, ads_config; };
static thread_local RecoilAngles recoil_angles = {};

void CWeaponShotEffector::Shot(CWeapon* weapon, bool player_camera, bool hip_fire)
{
	R_ASSERT(weapon);
	const int shot_index = _max(0, weapon->ShotsFired() - 1);
	if (shot_index == 0)
	{
		// m_shot_numer = 0; // it's now done in Reset()
		// Actor reinitializes the effector on weapon ID changes. Continue only a live tap train.
		if (!g_recoil_procedural || !m_actived || m_player_camera != player_camera)
			Reset();
	}
	m_shot_numer = shot_index;
	m_player_camera = player_camera && g_recoil_procedural;
	m_single_shot = (weapon->GetCurrentFireMode() == 1);

	// 仅同一次扣扳机的后续实射接管；实测间隔也能跟随变射速点射。
	const float elapsed = float(Device.dwTimeGlobal - m_last_shot_time) * 0.001f;
	const float period = weapon->GetCurrentFireMode() >= 2 ? weapon->ModeRPMScript() : weapon->RPMScript();
	if (m_player_camera && !m_single_shot && shot_index > 0 && m_actived && !m_shot_end &&
		elapsed <= 1.6f * _max(period, m_burst_interval) + 0.05f)
	{
		const float nominal = _max(period, 0.01f);
		// 实射时间有整帧量化误差，同帧补发不能拿零间隔计算角速度。
		const float sample = elapsed > 0.0f ? elapsed : nominal;
		const float previous = m_burst_interval > 0.0f ? m_burst_interval : nominal;
		const float interval = previous + 0.25f * (sample - previous);
		if (m_burst_interval == 0.0f)
		{
			// 固定首发已输出的弹性量，不清零位置或压枪抵扣；停火再释放一次。
			m_burst_target = m_burst_elastic; // 快速重开火只继承当前位移，不继承未输出的蓄量
			m_punch_vert = m_out_elastic;
			m_punch_vert_vel = 0.0f;
		}
		m_burst_interval = interval;
	}
	else
		m_burst_rate = m_burst_interval = m_burst_drift = 0.0f;
	m_releasing = false;
	m_tail_decay = 0.0f;
	m_release_samples = 0;

	CCartridge* ammo = !weapon->m_magazine.empty() ? &weapon->m_magazine.back() : (0);
	float k_cam_disp = ammo ? ammo->param_s.k_cam_dispersion : 1.0f;
	const auto adjusted_base = [&](float dispersion) {
		return dispersion * weapon->cur_silencer_koef.cam_dispersion
			* weapon->cur_scope_koef.cam_dispersion
			* weapon->cur_launcher_koef.cam_dispersion * k_cam_disp;
	};
	const float angle = adjusted_base(m_cam_recoil.Dispersion);
	const float d = m_cam_recoil.DispersionInc
		* weapon->cur_silencer_koef.cam_disper_inc
		* weapon->cur_scope_koef.cam_disper_inc
		* weapon->cur_launcher_koef.cam_disper_inc
		* (float)m_shot_numer;
	if (m_player_camera && g_recoil_debug)
		m_debug_section = weapon->cNameSect();
	recoil_angles = { angle, d, period, 0.f, 0.f };
	if (m_player_camera && hip_fire)
	{
		recoil_angles.ads_config = weapon->GetZoomCamDispersion();
		recoil_angles.ads_base = adjusted_base(recoil_angles.ads_config);
		recoil_angles.ads_frac = weapon->GetZoomCamDispersionFrac();
	}
	if (!m_actived || !m_player_camera || !m_single_shot || m_semi_hip != hip_fire)
		m_semi_reference = 0.f;
	m_semi_hip = hip_fire;
	Shot2(angle + d);
	recoil_angles = {};
}

void CWeaponShotEffector::Shot2(float angle)
{
	if (!g_recoil_procedural)
	{
		// —— 旧算法：每发累加 + 每帧线性回正 ——
		m_angle_vert += angle * (m_cam_recoil.DispersionFrac + m_Random.randF(-1.0f, 1.0f) * (1.0f - m_cam_recoil.
			DispersionFrac));

		clamp(m_angle_vert, -m_cam_recoil.MaxAngleVert, m_cam_recoil.MaxAngleVert);
		if (fis_zero(m_angle_vert - m_cam_recoil.MaxAngleVert))
		{
			m_angle_vert *= m_Random.randF(0.96f, 1.04f);
		}

		float rdm = m_Random.randF(-1.0f, 1.0f);

		if (g_decouple_horz_recoil)
		{
			m_angle_horz += rdm * m_cam_recoil.StepAngleHorz;
		}
		else
		{
			m_angle_horz += (m_angle_vert / m_cam_recoil.MaxAngleVert) * rdm * m_cam_recoil.StepAngleHorz;
		}

		clamp(m_angle_horz, -m_cam_recoil.MaxAngleHorz, m_cam_recoil.MaxAngleHorz);

		m_first_shot = true;
		m_actived = true;
		m_shot_end = false;
		return;
	}

	// —— 新算法 ——
	UpdateDerivedParams();

	// 每发的确定性分量（cam_dispersion_frac 越高越稳定），只向上抬
	const bool burst = m_player_camera && m_burst_interval > 0.0f;
	const float base = recoil_angles.base;
	const float d = recoil_angles.increment;
	const float pivot = deg2rad(0.7f);
	const float weapon_gain = burst ? 1.0f + g_recoil_weapon_contrast *
		clampr((base - pivot) / (base + pivot), -0.35f, 0.35f) : 1.0f;
	const float sample = m_Random.randF(-1.0f, 1.0f);
	const float variation = m_cam_recoil.DispersionFrac + sample * (1.0f - m_cam_recoil.DispersionFrac);
	// 水平耦合仍用原始角度和同一次随机采样。
	const float raw_kick = _max(0.0f, angle * variation);
	if (m_player_camera)
	{
		// 垂直只取修正后的本发基础值，不让逐发递增破坏稳定的平均速度。
		const float peak_limit = deg2rad(g_recoil_v2_max_peak);
		const auto vertical_peak = [peak_limit](float input, float factor) {
			return _min(peak_limit, _max(_max(0.f, input * factor),
				sqrtf(_max(0.f, input) * deg2rad(0.85f))) * g_recoil_v2_gain * 0.8f);
		};
		const float original_peak = vertical_peak(base, variation);
		float peak = original_peak;
		// 复用同一次随机采样，只补足腰射垂直峰值，不改变水平和侧倾。
		if (recoil_angles.ads_base > 0.f)
		{
			const float ads_variation = recoil_angles.ads_frac + sample * (1.f - recoil_angles.ads_frac);
			const float ads_peak = vertical_peak(recoil_angles.ads_base, ads_variation);
			peak = _min(peak_limit, _max(original_peak, 1.10f * ads_peak));
		}
		// V2.5：每发接管当前回拉。同帧补发或提前击发时，未输出的上升量不能丢失。
		const float pending = m_pulse.age < m_pulse.rise ?
			_max(0.f, (m_settled - m_angle_vert) + m_pulse.net + (m_pulse.held - m_out_elastic) + m_pulse.recover) : 0.f;
		const float lift = peak + pending;
		const float room = _max(0.f, peak * g_recoil_v2_capacity - m_out_elastic);
		float ratio = 0.f, guard = 0.f;
		float keep = g_recoil_v2_keep, gain = g_recoil_horz_drift;
		if (m_single_shot)
		{
			// 按离线扫描的固定基准判定，不随逐发随机数、弹药倍率或玩家调参切换保护。
			const auto reference_peak = [](float input, float frac) {
				return 2.f * _max(input * frac, sqrtf(_max(0.f, input) * deg2rad(0.85f)));
			};
			const float input = m_cam_recoil.Dispersion;
			const float frac = m_cam_recoil.DispersionFrac;
			const float vertical = _min(deg2rad(5.5f), _max(reference_peak(input, frac),
				1.10f * reference_peak(recoil_angles.ads_config, recoil_angles.ads_frac)));
			const float coupling = clampr(input * frac * 0.66f / _max(m_cam_recoil.MaxAngleVert, 1e-6f), 0.f, 1.f);
			const float horizontal = _min(m_cam_recoil.MaxAngleHorz, 2.f * _abs(m_cam_recoil.StepAngleHorz) * coupling);
			ratio = vertical > 0.f ? horizontal / vertical : 0.f;
			const float t = clampr((ratio - 0.30f) / 0.50f, 0.f, 1.f);
			guard = t * t * (3.f - 2.f * t);
			gain *= 1.f + guard * (g_recoil_v2_guard_horz - 1.f);
			keep += guard * (g_recoil_v2_guard_keep - keep);
		}
		const float recover = _min(lift * (1.f - keep), room);
		const float rise = g_recoil_v2_rise * 0.001f;
		m_settled = m_angle_vert;
		m_pulse = CameraPulse{0.f, recoil_angles.period > 0.f ? _min(rise, recoil_angles.period) : rise,
			g_recoil_v2_brake, g_recoil_v2_fall * 0.001f, m_out_elastic, recover, lift - recover,
			m_pulse.roll, 0.f, m_pulse.roll};
		const float limit = m_cam_recoil.MaxAngleVert;
		const float ref_before = m_horz_reference;
		const float target_before = m_horz_target;
		const float velocity_before = m_punch_horz_vel;
		// 单发模式只用本发冲击计算水平强度，保留已有漂移目标和弹簧状态。
		const float horz_kick = raw_kick*(1.f-m_punch_frac);
		m_horz_reference = _min(limit, (m_single_shot ? 0.f : m_horz_reference) + horz_kick);
		// 保留上述正式版参考量供全自动接续，仅增强本发水平输出。
		const bool remember = m_single_shot && guard == 0.f && !g_decouple_horz_recoil &&
			g_recoil_semi_memory > 0.f && g_recoil_semi_stack > 1.f;
		const float gap_ms = float(Device.dwTimeGlobal - m_last_shot_time);
		const float decay = remember && m_semi_reference > 0.f ? expf(-gap_ms / g_recoil_semi_memory) : 0.f;
		const float history = _min(m_semi_reference * decay, horz_kick * (g_recoil_semi_stack - 1.f));
		// 只放大本发继承的部分，不把增益写回记忆，避免逐发复乘。
		m_semi_reference = remember ? _min(limit, horz_kick + history) : 0.f;
		const float effective_ref = remember ? _min(limit, horz_kick + history * g_recoil_semi_gain) : m_horz_reference;
		const float scale = g_decouple_horz_recoil ? 1.f : effective_ref/_max(limit, 1e-6f);
		if (g_recoil_debug && m_single_shot && m_debug_section.size())
			Msg("[recoil] semi frame=%u hip=%d enabled=%d gap_ms=%.0f memory_ms=%.1f stack=%.2f decay=%.5f history_deg=%.6f effective_ref_deg=%.6f semi_gain=%.2f",
				Device.dwFrame, int(m_semi_hip), int(remember), m_actived ? gap_ms : -1.f, g_recoil_semi_memory,
				g_recoil_semi_stack, decay, rad2deg(history), rad2deg(effective_ref), g_recoil_semi_gain);
		const float direction = m_Random.randF(-1.f, 1.f);
		// 复用漂移方向，短偏转随本发冲击变化，不改变漂移目标或随机序列。
		const float rollLimit = deg2rad(0.45f) * g_recoil_v2_roll;
		const float rollKick = _min(original_peak * 0.32f * g_recoil_v2_roll, rollLimit);
		m_pulse.rollPeak = clampr(m_pulse.rollStart + direction * rollKick, -rollLimit, rollLimit);
		if (burst) m_burst_drift += (direction-m_burst_drift)*(1.f-expf(-m_burst_interval/0.22f));
		const float step = (burst ? m_burst_drift : direction)*m_cam_recoil.StepAngleHorz*gain*scale;
		m_horz_target = clampr(m_horz_target+step, -m_cam_recoil.MaxAngleHorz, m_cam_recoil.MaxAngleHorz);
		if (!burst) m_punch_horz_vel += step*m_punch_frac*m_spring_omega*2.7182818f;
		if (g_recoil_debug && m_debug_section.size())
		{
			Msg("[recoil] V2.5 section=%s base_deg=%.4f peak_deg=%.4f held_deg=%.4f rise_ms=%.1f net_deg=%.4f", m_debug_section.c_str(), rad2deg(base), rad2deg(peak), rad2deg(m_pulse.held), m_pulse.rise*1000.f, rad2deg(m_pulse.net));
			Msg("[recoil] hshot frame=%u time_ms=%u section=%s idx=%d single=%d burst=%d inc_deg=%.4f frac=%.4f raw_deg=%.4f ref0_deg=%.4f ref_deg=%.4f max_v_deg=%.4f max_h_deg=%.4f ltx_step_deg=%.4f decoupled=%d gain=%.4f scale=%.6f dir=%.6f drift=%.6f step_deg=%.4f target0_deg=%.4f target_deg=%.4f punch_frac=%.4f punch0_deg=%.4f vel0_dps=%.4f vel_dps=%.4f roll_peak_deg=%.4f",
				Device.dwFrame, Device.dwTimeGlobal, m_debug_section.c_str(), m_shot_numer, int(m_single_shot), int(burst),
				rad2deg(d), m_cam_recoil.DispersionFrac, rad2deg(raw_kick), rad2deg(ref_before), rad2deg(m_horz_reference),
				rad2deg(limit), rad2deg(m_cam_recoil.MaxAngleHorz), rad2deg(m_cam_recoil.StepAngleHorz), int(g_decouple_horz_recoil),
				gain, scale, direction, m_burst_drift, rad2deg(step), rad2deg(target_before), rad2deg(m_horz_target),
				m_punch_frac, rad2deg(m_punch_horz), rad2deg(velocity_before), rad2deg(m_punch_horz_vel), rad2deg(m_pulse.rollPeak));
			Msg("[recoil] guard frame=%u ratio=%.4f weight=%.4f gain=%.4f keep=%.4f", Device.dwFrame, ratio, guard, gain, keep);
		}
		m_last_shot_time = Device.dwTimeGlobal;
		m_first_shot = m_actived = true;
		m_shot_end = false;
		return;
	}
	if (burst && m_shot_numer > 0)
	{
		// 用第六发的配置强度代表整段连射，不随发数持续加速。
		const float reference = 5.0f * d / float(m_shot_numer);
		angle = base + ((base > 0.0f && reference > 0.0f)
			? reference / (1.0f + g_recoil_weapon_contrast * reference / (2.0f * base)) : reference);
	}
	// 连射采用随机分量的截零期望，避免逐发抽样改变爬升速度。
	const float frac = m_cam_recoil.DispersionFrac;
	const float mean = frac < 0.5f ? 0.25f / (1.0f - frac) : frac;
	const float kick = _max(0.0f, angle * (burst ? mean : variation));
	const bool player_tap = m_player_camera && !burst;
	// 弱冲击按武器基础值补足弹性，避免随机低值吞掉首发；不参与连射速率计算。
	const float tap_base = player_tap && base > 0.0f ? _max(kick, sqrtf(base * deg2rad(0.85f))) : kick;
	// 单发按同一峰值分配往返，保留约 10%；先限制峰值，避免弹性层被 3 度上限截断。
	const float tap_peak = player_tap ? _min(deg2rad(3.0f) / 0.9f, tap_base * g_recoil_single_gain * 0.8f) : 0.0f;
	const float elastic_kick = player_tap ? tap_peak * 0.9f : kick * m_punch_frac;
	const float net = player_tap ? tap_peak * 0.1f : kick - elastic_kick;
	const float horz_net = raw_kick - raw_kick * m_punch_frac;
	m_horz_reference = clampr(m_horz_reference + horz_net, 0.0f, m_cam_recoil.MaxAngleVert);
	const float before = m_angle_vert;
	m_angle_vert += burst ? net * g_recoil_burst_speed * weapon_gain : net;
	clamp(m_angle_vert, 0.0f, m_cam_recoil.MaxAngleVert);

	if (burst)
	{
		// 按剩余空间软饱和；本发只更新目标，不重置当前位移。
		const float cap = deg2rad(g_recoil_burst_elastic_max);
		if (cap > 0.0f)
			m_burst_target += _max(0.0f, cap - m_burst_target) * (1.0f - expf(-kick * g_recoil_burst_elastic * weapon_gain / cap));

		// 每发只登记净角度。按标称间隔匀速消化，剩余角度只限幅，不再追赶。
		const float period = recoil_angles.period > 0.0f ? recoil_angles.period : m_burst_interval;
		m_burst_rate = net * g_recoil_burst_speed * weapon_gain / _max(period, 0.01f);
	}

	// 水平改为低频漂移：每发只给目标一点点步进，Update 中平滑靠拢，避免左右抽动
	float scale = 1.0f;
	if (!g_decouple_horz_recoil && !fis_zero(m_cam_recoil.MaxAngleVert))
		scale = (m_player_camera ? m_horz_reference : m_angle_vert) / m_cam_recoil.MaxAngleVert;

	const float direction = m_Random.randF(-1.0f, 1.0f);
	if (burst)
		m_burst_drift += (direction - m_burst_drift) * (1.0f - expf(-m_burst_interval / 0.22f));
	const float horz_step = (burst ? m_burst_drift : direction) * m_cam_recoil.StepAngleHorz * g_recoil_horz_drift * scale;
	m_horz_target += horz_step;
	clamp(m_horz_target, -m_cam_recoil.MaxAngleHorz, m_cam_recoil.MaxAngleHorz);

	// 给临界阻尼弹簧一个速度冲量：峰值约为 kick * m_punch_frac，无明显过冲
	const float impulse = m_spring_omega * 2.7182818f;
	// 玩家垂直冲击用快慢两个衰减率，峰值归一化后仍按弹性比例分配。
	// exp(-ωt/4) - exp(-3ωt) 在 t = ln(12)/(2.75ω) 处达到峰值。
	const float vert_impulse = m_player_camera ? m_spring_omega * 3.759f : impulse;
	if (!burst)
	{
		m_punch_vert_vel += elastic_kick * vert_impulse;
		m_punch_horz_vel += horz_step * m_punch_frac * impulse;
	}

	if (g_recoil_debug && m_player_camera && m_debug_section.size())
	{
		// 同帧补发间隔为零；新生命周期无前一发。当前发尚未应用，只报上次实际输出。
		const float ms = m_actived ? float(Device.dwTimeGlobal - m_last_shot_time) : -1.0f;
		Msg("[recoil] shot section=%s interval_ms=%.0f kick_deg=%.5f net_deg=%.5f burst_target_deg_s=%.4f last_output_post_credit_deg_s=%.4f charge_deg=%.5f elastic_deg=%.5f cap_deg=%.4f base_deg=%.5f weapon_gain=%.5f single_gain=%.5f",
			m_debug_section.c_str(), ms, rad2deg(kick), rad2deg(m_angle_vert - before), rad2deg(m_burst_rate),
			rad2deg(m_last_output_rate), rad2deg(m_burst_target), rad2deg(m_burst_elastic), g_recoil_burst_elastic_max,
			rad2deg(base), weapon_gain, burst ? 1.0f : g_recoil_single_gain);
	}
	m_last_shot_time = Device.dwTimeGlobal;
	m_recovering = false;

	m_first_shot = true;
	m_actived = true;
	m_shot_end = false;
}

void CWeaponShotEffector::Relax()
{
	float time_to_relax = _abs(m_angle_vert) / m_cam_recoil.RelaxSpeed;
	float relax_speed_horz = (fis_zero(time_to_relax)) ? 0.0f : _abs(m_angle_horz) / time_to_relax;

	float dt = Device.fTimeDelta;

	if (m_angle_horz >= 0.0f) // h
	{
		m_angle_horz -= relax_speed_horz * dt;
	}
	else
	{
		m_angle_horz += relax_speed_horz * dt;
	}

	if (m_angle_vert >= 0.0f) // v
	{
		m_angle_vert -= m_cam_recoil.RelaxSpeed * dt;
		if (m_angle_vert < 0.0f)
		{
			m_angle_vert = 0.0f;
			m_actived = false;
		}
	}
	else
	{
		m_angle_vert += m_cam_recoil.RelaxSpeed * dt;
		if (m_angle_vert > 0.0f)
		{
			m_angle_vert = 0.0f;
			m_actived = false;
		}
	}
}

// 从现有 cam_* 参数与控制台变量换算弹簧与恢复参数
void CWeaponShotEffector::UpdateDerivedParams()
{
	const float hz = clampr(g_recoil_spring_hz, 2.0f, 20.0f);
	m_spring_omega = 2.0f * PI * hz;
	m_punch_frac = clampr(g_recoil_punch_frac, 0.0f, 1.0f);
	m_recover_frac = clampr(g_recoil_recover_frac, 0.0f, 1.0f);

	// 复用 cam_relax_speed：回正越快的武器，停火恢复也越快
	const float relax_deg = rad2deg(m_cam_recoil.RelaxSpeed);
	const float speed_k = clampr(relax_deg / 10.0f, 0.5f, 2.0f);

	m_recover_delay = clampr(g_recoil_recover_delay / speed_k, 0.05f, 1.0f);
	m_recover_tau = clampr(g_recoil_recover_time / speed_k, 0.05f, 2.0f) / 3.0f;
}

void CWeaponShotEffector::UpdatePulses(float dt)
{
	auto& p = m_pulse;
	p.age += dt;
	const bool live = p.age < p.rise + p.fall;
	float elastic = 0.f;
	float progress = 1.f;
	if (p.age < p.rise)
	{
		// 匀速起步，峰前匀减速至零；旧回拉量在上升段保持不变。
		const float t = p.age / p.rise;
		const float v = 1.f / (1.f - 0.5f * p.brake);
		progress = t < 1.f - p.brake ? v*t : 1.f - v*(1.f-t)*(1.f-t)/(2.f*p.brake);
		elastic = p.held + p.recover * progress;
	}
	else if (live)
	{
		const float u = (p.age - p.rise) / p.fall;
		const float remaining = 1.f - u*u*(3.f - 2.f*u);
		elastic = (p.held + p.recover) * remaining;
	}

	// 镜头倾斜独立于垂直响应：匀速倾斜，到峰后立即匀速回正。
	constexpr float rollRise = 0.016f, rollFall = 0.064f;
	if (p.age < rollRise)
		p.roll = p.rollStart + (p.rollPeak - p.rollStart) * (p.age / rollRise);
	else
		p.roll = p.rollPeak * _max(0.f, 1.f - (p.age - rollRise) / rollFall);
	m_angle_vert = m_settled + p.net * progress;
	// 只登记实际输出的弹性变化，保持主动压枪抵扣独立于永久量。
	m_delta_elastic = elastic - m_out_elastic;
	m_out_elastic = elastic;
	m_out_vert = m_angle_vert + elastic;
	m_angle_horz += (m_horz_target-m_angle_horz)*(1.f-expf(-dt/0.07f));
	recoil_spring_step(m_punch_horz, m_punch_horz_vel, m_spring_omega, dt);
	const float tau = clampr(g_recoil_aim_smooth, 0.001f, 0.2f);
	m_aim_horz += (m_angle_horz-m_aim_horz)*(1.f-expf(-dt/tau));
	m_out_horz += (m_aim_horz+m_punch_horz-m_out_horz)*(1.f-expf(-2.f*dt/tau));
	if (m_shot_end && !live && p.roll == 0.f && _abs(m_out_horz-m_horz_target)<1e-5f && _abs(m_punch_horz_vel)<1e-4f)
		m_actived = false;
}

void CWeaponShotEffector::UpdateProcedural(float dt)
{
	UpdateDerivedParams();
	if (m_player_camera)
	{
		UpdatePulses(dt);
		return;
	}

	// 没有后续实射时也能退出接管，避免断火时冻结首发弹性量。
	const bool burst = m_player_camera && m_burst_interval > 0.0f;
	if (burst && float(Device.dwTimeGlobal - m_last_shot_time) * 0.001f > 1.6f * m_burst_interval + 0.05f)
		m_shot_end = true;
	const bool holding = burst && !m_shot_end;
	// 静止起步时 (1 + ωt)exp(-ωt) ≈ 0.05。首发残量与连射层共用释放时间。
	const float release_omega = 4.744f / _max(g_recoil_burst_release, 0.01f);
	if (burst && !holding && !m_releasing)
	{
		m_releasing = true;
		m_release_samples = g_recoil_debug ? 8 : 0;
		const float pending = m_angle_vert - m_aim_vert;
		// 指数减速的初速为原上抬速度，积分恰好等于实射余量。
		m_tail_decay = pending > 0.0f && m_burst_rate > 0.0f ? m_burst_rate / pending : release_omega;
	}

	// 1. 水平瞄准向漂移目标平滑靠拢，避免每发硬跳
	if (!fis_zero(dt))
	{
		const float k = 1.0f - expf(-dt / 0.07f);
		m_angle_horz += (m_horz_target - m_angle_horz) * k;
	}
	clamp(m_angle_horz, -m_cam_recoil.MaxAngleHorz, m_cam_recoil.MaxAngleHorz);

	// 2. 瞬时冲击弹簧：临界阻尼，与射速无关，多次冲量自然叠加
	if (m_releasing)
		recoil_spring_step(m_punch_vert, m_punch_vert_vel, release_omega, dt);
	else if (m_player_camera && !holding)
	{
		// 过阻尼解析解：快速起跳、缓慢释放。下一发只增加速度，不重置剩余位移。
		const float slow = 0.25f * m_spring_omega;
		const float fast = 3.0f * m_spring_omega;
		const float a = (m_punch_vert_vel + fast * m_punch_vert) / (fast - slow);
		const float tail = a * expf(-slow * dt);
		const float attack = (m_punch_vert - a) * expf(-fast * dt);
		m_punch_vert = tail + attack;
		m_punch_vert_vel = -slow * tail - fast * attack;
	}
	else if (!m_player_camera)
		recoil_spring_step(m_punch_vert, m_punch_vert_vel, m_spring_omega, dt);
	recoil_spring_step(m_punch_horz, m_punch_horz_vel, m_spring_omega, dt);

	// 安全上限：冲击只负责少量视觉/瞄准偏摆，绝不允许累积成大幅位移
	const float max_punch = deg2rad(3.0f);
	clamp(m_punch_vert, -max_punch, max_punch);
	clamp(m_punch_horz, -max_punch, max_punch);

	// 3. 停火恢复（可选，默认关闭）
	if (g_recoil_auto_recover && m_shot_end)
	{
		const u32 elapsed = Device.dwTimeGlobal - m_last_shot_time;
		if (!m_recovering && elapsed >= u32(m_recover_delay * 1000.0f))
		{
			m_recovering = true;
			m_reference_floor = m_horz_reference * (1.0f - m_recover_frac);
			m_recover_floor_vert = m_angle_vert * (1.0f - m_recover_frac);
			m_recover_floor_horz = m_angle_horz * (1.0f - m_recover_frac);
		}

		if (m_recovering && !fis_zero(dt))
		{
			const float k = 1.0f - expf(-dt / m_recover_tau);
			m_horz_reference += (m_reference_floor - m_horz_reference) * k;
			m_angle_vert += (m_recover_floor_vert - m_angle_vert) * k;
			m_angle_horz += (m_recover_floor_horz - m_angle_horz) * k;
			m_horz_target += (m_recover_floor_horz - m_horz_target) * k;
		}
	}
	else if (!m_shot_end)
	{
		m_recovering = false;
	}

	// 4. 把瞄准目标平滑成连续曲线：每发的阶跃被铺开，连射时不再有锯齿感
	if (!fis_zero(dt))
	{
		const float tau = clampr(g_recoil_aim_smooth, 0.001f, 0.2f);
		const float k = 1.0f - expf(-dt / tau);
		// 持续上抬在冲击峰值附近基本到位，避免继续爬升抵消弹簧回落。
		const float vert_tau = m_player_camera ? _min(tau, 0.45f / m_spring_omega) : tau;
		const float remaining = m_angle_vert - m_aim_vert;
		if (holding)
			m_aim_vert += _min(_max(remaining, 0.0f), m_burst_rate * dt);
		else if (m_releasing && remaining > 0.0f && !m_recovering)
		{
			// 停火后只消化实射余量，限速并在最后一段指数减速，避免突然补抬。
			m_aim_vert += remaining * (1.0f - expf(-dt * m_tail_decay));
		}
		else
			m_aim_vert += remaining * (1.0f - expf(-dt / vert_tau));
		m_aim_horz += (m_angle_horz - m_aim_horz) * k;
	}

	// 5. 输出级平滑：对“瞄准 + 冲击”的总量再滤一次，消除每发交接处的斜率折角
	m_delta_elastic = 0.0f;
	if (!fis_zero(dt))
	{
		const float tau_out = clampr(g_recoil_aim_smooth * 0.5f, 0.001f, 0.1f);
		const float k = 1.0f - expf(-dt / tau_out);
		// 总输出和抵扣账本必须使用同一垂直滤波系数。
		const float vert_out = m_player_camera ? _min(tau_out, 0.40f / m_spring_omega) : tau_out;
		const float kv = 1.0f - expf(-dt / vert_out);
		m_delta_elastic = (m_punch_vert - m_out_elastic) * kv;
		m_out_elastic += m_delta_elastic;

		// 连射层单独平滑，停火立即丢弃未输出的目标，避免二次滤波继续补抬。
		const float previous = m_burst_elastic;
		const float cap = deg2rad(g_recoil_burst_elastic_max);
		if (holding)
		{
			m_burst_target = _min(m_burst_target, cap);
			const float tau = clampr(g_recoil_aim_smooth, 0.001f, 0.2f);
			m_burst_elastic += (m_burst_target - previous) * (1.0f - expf(-dt / tau));
			// 取解析曲线帧末导数，末发即停时不把尚未输出的新目标算入速度。
			m_burst_velocity = (m_burst_target - m_burst_elastic) / tau;
		}
		else
		{
			m_burst_target = 0.0f;
			// 重开火首发仍让旧弹性独立走完，不重复登记到首发弹簧。
			recoil_spring_step(m_burst_elastic, m_burst_velocity, release_omega, dt);
			if (m_burst_elastic <= 0.0f || m_burst_elastic > _max(previous, cap))
			{
				m_burst_elastic = clampr(m_burst_elastic, 0.0f, _max(previous, cap));
				m_burst_velocity = 0.0f;
			}
		}
		// 两层弹性合并后只交给 ChangeHP 抵扣一次。
		m_delta_elastic += m_burst_elastic - previous;
		m_out_vert += (m_aim_vert + m_punch_vert - m_out_vert) * kv;
		m_out_horz += (m_aim_horz + m_punch_horz - m_out_horz) * k;
	}

	// 6. 弹簧与平滑都结束后停用，交给 update_camera 移除
	if (m_actived && m_shot_end)
	{
		const bool punch_done = m_burst_elastic == 0.0f && m_burst_velocity == 0.0f && m_burst_target == 0.0f &&
			_abs(m_punch_vert) + _abs(m_punch_horz) < 1e-4f &&
			_abs(m_punch_vert_vel) + _abs(m_punch_horz_vel) < 1e-4f && m_out_elastic < 1e-4f;
		bool aim_done = _abs(m_angle_vert - m_aim_vert) < 1e-4f &&
			_abs(m_angle_horz - m_aim_horz) < 1e-4f && _abs(m_horz_target - m_angle_horz) < 1e-4f;
		const bool out_done = _abs(m_out_vert - (m_aim_vert + m_punch_vert)) < 1e-4f &&
			_abs(m_out_horz - (m_aim_horz + m_punch_horz)) < 1e-4f;
		if (g_recoil_auto_recover)
		{
			aim_done = aim_done && m_recovering &&
				_abs(m_angle_vert - m_recover_floor_vert) < 1e-4f &&
				_abs(m_angle_horz - m_recover_floor_horz) < 1e-4f;
		}
		if (punch_done && aim_done && out_done)
		{
			m_actived = false;
		}
	}
}

void CWeaponShotEffector::Update()
{
	if (!g_recoil_procedural)
	{
		// —— 旧算法 ——
		// 切换到旧算法时清零弹簧状态，避免残留冲击一直算进总量
		m_pulse = {};
		m_settled = 0.f;
		m_player_camera = false;
		m_out_elastic = m_delta_elastic = m_visible_elastic = m_manual_credit = 0.0f;
		m_burst_target = m_burst_elastic = 0.0f;
		m_burst_rate = m_burst_interval = m_burst_drift = 0.0f;
		m_releasing = false;
		m_tail_decay = m_burst_velocity = m_last_output_rate = 0.0f;
		m_release_samples = 0;
		m_horz_reference = m_angle_vert;
		m_punch_vert = m_punch_horz = 0.0f;
		m_punch_vert_vel = m_punch_horz_vel = 0.0f;
		m_aim_vert = m_angle_vert;
		m_aim_horz = m_angle_horz;
		m_out_vert = m_aim_vert;
		m_out_horz = m_aim_horz;

		if (m_actived && m_cam_recoil.ReturnMode /*|| m_single_shot*/)
		{
			Relax();
		}

		if (!m_cam_recoil.ReturnMode && m_shot_end && !m_single_shot)
		{
			m_actived = false;
		}
	}
	else
	{
		float dt = Device.fTimeDelta;
		clamp(dt, 0.0f, 0.05f);
		UpdateProcedural(dt);
	}

	// 新旧算法都按“平滑后的输出量”计算增量
	const float total_vert = m_out_vert + m_burst_elastic;
	const float total_horz = m_out_horz;

	m_delta_vert = total_vert - m_prev_angle_vert;
	m_delta_horz = total_horz - m_prev_angle_horz;

	// 单帧增量安全上限，防止任何异常状态把镜头一次甩飞
	const float max_delta = deg2rad(3.0f);
	m_camera_delta_pending = m_player_camera && g_recoil_procedural;
	// The player camera clamps the combined delta after accounting for elastic return.
	if (!m_camera_delta_pending)
		clamp(m_delta_vert, -max_delta, max_delta);
	clamp(m_delta_horz, -max_delta, max_delta);

	if (g_recoil_debug && m_camera_delta_pending && m_debug_section.size())
		Msg("[recoil] hframe frame=%u time_ms=%u dt_ms=%.3f age_ms=%.3f end=%d active=%d ref_deg=%.5f target_deg=%.5f aim_deg=%.5f punch_deg=%.5f vel_dps=%.5f out_deg=%.5f raw_dh_deg=%.6f dh_deg=%.6f dv_deg=%.6f roll_deg=%.5f",
			Device.dwFrame, Device.dwTimeGlobal, Device.fTimeDelta*1000.f, m_pulse.age*1000.f, int(m_shot_end), int(m_actived),
			rad2deg(m_horz_reference), rad2deg(m_horz_target), rad2deg(m_aim_horz), rad2deg(m_punch_horz), rad2deg(m_punch_horz_vel),
			rad2deg(total_horz), rad2deg(total_horz-m_prev_angle_horz), rad2deg(m_delta_horz), rad2deg(m_delta_vert), rad2deg(m_pulse.roll));

	m_prev_angle_vert = total_vert;
	m_prev_angle_horz = total_horz;

	//	Msg( " <<[%d]  v=%.4f  dv=%.4f   a=%d s=%d  fr=%d", m_shot_numer, m_angle_vert, m_delta_vert, m_actived, m_first_shot, Device.dwFrame );
}

void CWeaponShotEffector::GetDeltaAngle(Fvector& angle)
{
	angle.x = -m_angle_vert;
	angle.y = -m_angle_horz;
	angle.z = 0.0f;
}

void CWeaponShotEffector::GetLastDelta(Fvector& delta_angle)
{
	delta_angle.x = -m_delta_vert;
	delta_angle.y = -m_delta_horz;
	delta_angle.z = 0.0f;
}

void CWeaponShotEffector::SetRndSeed(s32 Seed)
{
	if (m_LastSeed == 0)
	{
		m_LastSeed = Seed;
		//		m_Random.seed		(Seed);
		m_Random.seed(Device.dwFrame);
	}
}

void CWeaponShotEffector::RecordMousePitch(float down)
{
	if (g_recoil_procedural && m_player_camera && down > 0.0f)
		m_manual_credit = _min(m_visible_elastic, m_manual_credit + down);
}

void CWeaponShotEffector::ChangeHP(float* pitch, float* yaw, float upward_room)
{
	if (g_recoil_procedural && m_player_camera)
	{
		// ProcessCam prepares a delta; it is not visible until the actor applies it here.
		if (!m_camera_delta_pending)
			return;
		m_camera_delta_pending = false;
		const float limit = deg2rad(3.0f);
		const float rise_room = _min(limit, upward_room);
		if (m_delta_elastic > 0.0f)
			m_visible_elastic += _min(m_delta_elastic, clampr(m_delta_vert, 0.0f, rise_room));
		else
		{
			const float fall = _min(-m_delta_elastic, m_visible_elastic);
			const float covered = _min(fall, m_manual_credit);
			m_manual_credit -= covered;
			m_visible_elastic -= fall;
			// Replace the model's fall with the unpaid part of the visible fall.
			m_delta_vert -= m_delta_elastic + (fall - covered);
		}
		clamp(m_delta_vert, -limit, rise_room);
		// 以实际帧时长换算，向上为正；不包含鼠标输入。
		m_last_output_rate = Device.fTimeDelta > 0.0f ? m_delta_vert / Device.fTimeDelta : 0.0f;
		if (g_recoil_debug && m_release_samples > 0 && m_debug_section.size() && Device.fTimeDelta > 0.0f)
		{
			Msg("[recoil] release section=%s sample=%d since_shot_ms=%u elastic_deg=%.5f elastic_model_deg_s=%.4f output_post_credit_deg_s=%.4f",
				m_debug_section.c_str(), 9 - m_release_samples, Device.dwTimeGlobal - m_last_shot_time,
				rad2deg(m_burst_elastic), rad2deg(m_burst_velocity), rad2deg(m_last_output_rate));
			--m_release_samples;
		}
	}
	*pitch -= m_delta_vert; // y = pitch = p = vert
	*yaw -= m_delta_horz; // x = yaw   = h = horz

	//	if ( m_first_shot )
	//	{
	//		m_first_shot_pos = *pitch;
	//		m_first_shot = false;
	//	}

	//	if ( m_cam_recoil.ReturnMode && m_cam_recoil.StopReturn && (*pitch > m_first_shot_pos + 0.1f) )
	//	{
	//		m_actived = false;
	//	}
	//	Msg( "[%d]  pitch = %.4f   yaw = %.4f    fs=%d    a=%d  fr=%d", m_shot_numer, *pitch, *yaw, m_first_shot, m_actived, Device.dwFrame );
}

//-----------------------------------------------------------------------------
// Camera shot effector
//-----------------------------------------------------------------------------

CCameraShotEffector::CCameraShotEffector(const CameraRecoil& cam_recoil)
	: CEffectorCam(eCEShot, 100000.0f)
{
	CWeaponShotEffector::Initialize(cam_recoil);
	m_pActor = NULL;
	m_WeaponID = (u16)-1;
}

CCameraShotEffector::~CCameraShotEffector()
{
}

BOOL CCameraShotEffector::ProcessCam(SCamEffectorInfo& info)
{
	Update();
	// 仅绕当前视线旋转画面，不把倾斜写入瞄准方向。
	const float roll = ShotRoll();
	if (roll != 0.f)
	{
		Fvector right;
		right.crossproduct(info.n, info.d);
		info.n.mul(cosf(roll)).mad(right, sinf(roll));
	}
	return TRUE;
}
