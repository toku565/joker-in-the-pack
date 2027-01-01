#pragma once

#include "../Core/JIPMachines.h"

namespace jip
{
	// 装置・手持ち・物理を必ず同じ刻みで進める。
	class CardToolClock
	{
	public:
		template<class Machines, class Hand, class Physics>
		int Advance(float Seconds, Machines StepMachines, Hand StepHand, Physics StepPhysics, bool bFirstHandOnly = false)
		{
			const int Count = Time.Advance(Seconds);
			for (int I = 0; I < Count; ++I)
			{
				++Step;
				StepMachines();
				if (!bFirstHandOnly || I == 0) { StepHand(); }
				StepPhysics();
			}
			return Count;
		}

		// 刻みごとの丸めで2秒の実績が早まらないよう、端数を残す。
		int BlowerMilliseconds(int Steps)
		{
			const int Total = BlowerRemainder + Steps * 1000;
			BlowerRemainder = Total % MachineStepsPerSecond;
			return Total / MachineStepsPerSecond;
		}

		uint64_t Number() const { return Step; }

	private:
		MachineClock Time;
		int BlowerRemainder = 0;
		uint64_t Step = 0;
	};
}
