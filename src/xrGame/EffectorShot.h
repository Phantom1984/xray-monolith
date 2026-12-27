// EffectorShot.h: interface for the CCameraShotEffector class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "CameraEffector.h"
#include "../xrEngine/cameramanager.h"
#include "Actor.h"
#include "CameraRecoil.h"

class CWeapon;

class CWeaponShotEffector
{
protected:
	CameraRecoil m_cam_recoil;

	float m_angle_vert;
	float m_angle_horz;

	float m_prev_angle_vert;
	float m_prev_angle_horz;

	float m_delta_vert;
	float m_delta_horz;

	int m_shot_numer;
	bool m_shot_end;
	bool m_first_shot;
	//	float			m_first_shot_pos;

	bool m_actived;
	bool m_single_shot;

private:
	CRandom m_Random;
	s32 m_LastSeed;

	// —— 程序化后坐力状态（CoD / Insurgency 风格）——
	// 持续瞄准后坐力沿用 m_angle_vert / m_angle_horz，这里额外维护瞬时弹簧与恢复状态
	float m_punch_vert; // 瞬时冲击的当前垂直偏移（弧度）
	float m_punch_horz; // 瞬时冲击的当前水平偏移（弧度）
	float m_punch_vert_vel; // 垂直弹簧速度
	float m_punch_horz_vel; // 水平弹簧速度
	float m_horz_target; // 水平瞄准漂移目标，Update 中平滑靠拢

	// 平滑后实际写入镜头的瞄准偏移：把每发的瞬时阶跃铺开成连续曲线，消除锯齿感
	float m_aim_vert;
	float m_aim_horz;

	// V2.5：共享回拉，垂直角按击发年龄直接采样，不再二次平滑。
	struct CameraPulse
	{
		float age, rise, brake, fall, held, recover, net;
		float rollStart, rollPeak, roll;
	};
	CameraPulse m_pulse{};
	float m_settled = 0.f;
	void UpdatePulses(float dt);
	float m_out_vert;
	float m_out_horz;
	bool m_player_camera;
	bool m_camera_delta_pending;
	float m_out_elastic; // 弹簧通过最终输出滤波后的分量
	float m_delta_elastic;
	float m_visible_elastic; // 已写入镜头、尚未回落的弹性量
	float m_manual_credit; // visible 中已被鼠标向下补偿的部分

	float m_burst_velocity; // 当前弹性速度（弧度/秒），停火时连续接管
	float m_tail_decay; // 净上抬余量的减速系数（1/秒）
	bool m_releasing;
	shared_str m_debug_section;
	float m_last_output_rate; // 上次镜头应用的抵扣后速度（弧度/秒）
	int m_release_samples;
	float m_burst_target; // 连射弹性目标（弧度），仅实射时蓄积
	float m_burst_elastic; // 已平滑的独立弹性输出（弧度）
	float m_horz_reference; // 水平耦合沿用未乘连射倍率的垂直角度
	float m_semi_reference = 0.f; // 单发增强量独立保存，不传入连射参考量
	bool m_semi_hip = false;
	float m_burst_rate; // 连射净上抬速度（弧度/秒）
	float m_burst_interval; // 实际射击间隔（秒），零表示单发路径
	float m_burst_drift; // 连射期间有方向持续性的水平偏移系数
	u32 m_last_shot_time; // 最后一次射击的时间（ms），用于判定停火
	bool m_recovering; // 是否已进入停火恢复阶段
	float m_recover_floor_vert; // 恢复目标（保留一部分偏移，不回到 0）
	float m_reference_floor; // 水平耦合基准的停火恢复下限
	float m_recover_floor_horz;

	// 由现有 cam_* 参数换算出的弹簧/恢复参数
	float m_spring_omega; // 弹簧角频率（rad/s）
	float m_recover_tau; // 恢复时间常数（秒）
	float m_recover_delay; // 停火后开始恢复的延迟（秒）
	float m_recover_frac; // 恢复比例
	float m_punch_frac; // 瞬时冲击占每发后坐力的比例

public:
	CWeaponShotEffector();

	virtual ~CWeaponShotEffector()
	{
	};

	void Initialize(const CameraRecoil& cam_recoil);
	void UpdateCameraRecoil(const CameraRecoil& cam_recoil);
	void Reset();

	IC bool IsActive() { return m_actived; }
	//		void	SetActive			(bool Active)		{			m_actived = Active;		}
	IC void StopShoting() { m_shot_end = true; }

	void Update();

	void SetRndSeed(s32 Seed);

	void Shot(CWeapon* weapon, bool player_camera = false, bool hip_fire = false);
	void Shot2(float angle);

	void GetDeltaAngle(Fvector& angle);
	void GetLastDelta(Fvector& delta_angle);
	void RecordMousePitch(float down);
	void ChangeHP(float* pitch, float* yaw, float upward_room);

protected:
	float ShotRoll() const { return m_player_camera ? m_pulse.roll : 0.f; }
	void Relax();

	// —— 程序化后坐力 ——
	void UpdateDerivedParams(); // 从 cam_* 参数与控制台变量换算弹簧参数
	void UpdateProcedural(float dt); // 弹簧积分、水平漂移与停火恢复
};

class CCameraShotEffector : public CWeaponShotEffector, public CEffectorCam
{
protected:
	CActor* m_pActor;
public:
	//-					CCameraShotEffector	(float max_angle, float relax_speed, float max_angle_horz, float step_angle_horz, float angle_frac);
	CCameraShotEffector(const CameraRecoil& cam_recoil);
	virtual ~CCameraShotEffector();

	virtual BOOL ProcessCam(SCamEffectorInfo& info);
	virtual void SetActor(CActor* pActor) { m_pActor = pActor; };

	virtual CCameraShotEffector* cast_effector_shot() { return this; }
	u16 m_WeaponID;
};
