//
// Snow Flake Project
// ---------------------------------------------------------------------------
// (c)2017 by Lucky Resistor. See LICENSE for details.
// https://luckyresistor.me
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License along
// with this program; if not, write to the Free Software Foundation, Inc.,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
//
#include "Display.hpp"


#include "Configuration.hpp"
#include "Hardware.hpp"
#include "Helper.hpp"

#include "Chip.hpp"

#include <cstring>


namespace Display {


/// The masks for all LEDs in the order of the display.
///
const uint32_t cLedMask0 = (1UL<<0);
const uint32_t cLedMask1 = (1UL<<3);
const uint32_t cLedMask2 = (1UL<<6);
const uint32_t cLedMask3 = (1UL<<9);
const uint32_t cLedMask4 = (1UL<<16);
const uint32_t cLedMask5 = (1UL<<19);
const uint32_t cLedMask6 = (1UL<<1);
const uint32_t cLedMask7 = (1UL<<4);
const uint32_t cLedMask8 = (1UL<<7);
const uint32_t cLedMask9 = (1UL<<10);
const uint32_t cLedMask10 = (1UL<<17);
const uint32_t cLedMask11 = (1UL<<22);
const uint32_t cLedMask12 = (1UL<<2);
const uint32_t cLedMask13 = (1UL<<5);
const uint32_t cLedMask14 = (1UL<<8);
const uint32_t cLedMask15 = (1UL<<11);
const uint32_t cLedMask16 = (1UL<<18);
const uint32_t cLedMask17 = (1UL<<23);
const uint32_t cLedMask18 = (1UL<<24);

/// The LED masks in an array.
///
__aligned(4) const uint32_t cLedMasks[cLedCount] = {
	cLedMask0,
	cLedMask1,
	cLedMask2,
	cLedMask3,
	cLedMask4,
	cLedMask5,
	cLedMask6,
	cLedMask7,
	cLedMask8,
	cLedMask9,
	cLedMask10,
	cLedMask11,
	cLedMask12,
	cLedMask13,
	cLedMask14,
	cLedMask15,
	cLedMask16,
	cLedMask17,
	cLedMask18
};

/// The port mask for all pins used for LEDs
///
const uint32_t cPortMaskLed =
	cLedMask0|cLedMask1|cLedMask2|cLedMask3|cLedMask4|cLedMask5|cLedMask6|cLedMask7|
	cLedMask8|cLedMask9|cLedMask10|cLedMask11|cLedMask12|cLedMask13|cLedMask14|cLedMask15|
	cLedMask16|cLedMask17|cLedMask18;

/// The number of initial LED masks.
///
const uint8_t cInitialLedMaskCount = 12;

/// The logarithmic timing values
///
__aligned(4) const uint16_t cTimingValues[cMaximumLevel] {
	250, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 120, 132, 138, 141,
	145, 149, 154, 158, 163, 168, 174, 180,
	186, 193, 200, 207, 215, 223, 232, 242,
	252, 263, 274, 286, 299, 313, 327, 343,
	359, 376, 395, 414, 435, 457, 481, 506,
	532, 561, 591, 622, 656, 692, 730, 771,
	814, 859, 908, 959, 1014, 1072, 1134, 1200, // Compensate last value.
};

/// The timing for the initial values.
///
__aligned(4) const uint32_t cInitialTimingValues[cInitialLedMaskCount] {
	0, 0, 0, 0, 2, 8, 16, 18, 20, 32, 44, 50,
};


/// The counter for the PWM
///
/// __aligned(4) is intentionally omitted: on Cortex-M0+, LDRB/STRB are single
/// instructions and therefore inherently atomic regardless of alignment. Forcing
/// 4-byte alignment on a uint8_t wastes 3 bytes of BSS per variable for no gain.
///
uint8_t gPwmCounter = 0;

/// Double-buffered LED brightness levels (0 to cMaximumLevel).
///
/// The back buffer (index = gDisplayedBufferIndex ^ 1) is written by the main
/// loop via setLedLevel(). The front buffer (index = gDisplayedBufferIndex) is
/// read by the ISR on every regular PWM step to compute the PORT mask on-the-fly.
///
__aligned(4) uint8_t gLevel[2][cLedCount];

/// Double-buffered pre-computed PORT masks for the timing-critical initial PWM
/// steps (indices 0 through cInitialLedMaskCount-1).
///
/// These 12 steps are written back-to-back with cycle-exact NOP delays, so their
/// masks must already be computed before the ISR runs rather than derived from
/// gLevel at interrupt time.
///
__aligned(4) uint32_t gInitialMasks[2][cInitialLedMaskCount];

/// The currently displayed buffer index (0 or 1).
/// Volatile because it is written by the main loop and read by the ISR.
/// No forced alignment needed — LDRB/STRB are atomic on Cortex-M0+.
///
volatile uint8_t gDisplayedBufferIndex = 0;

/// The frame counter for the display.
/// Volatile because it is written by the ISR and polled by the main loop.
/// No forced alignment needed — LDRB/STRB are atomic on Cortex-M0+.
///
volatile uint8_t gFrameCounter = 0;


/// Calculate the initial LED masks for the given buffer index.
///
/// Uses the same bucket-sort approach as the original calculateLedMasksForBuffer,
/// but restricted to the first cInitialLedMaskCount steps only. LEDs whose
/// level falls within [1, cInitialLedMaskCount) have a brief on-time that must
/// be pre-computed; LEDs at or above cInitialLedMaskCount remain active through
/// the entire initial sequence and are handled on-the-fly in the regular ISR path.
///
/// O(N+M) where N = cLedCount (19) and M = cInitialLedMaskCount (12).
///
__attribute__((optimize(3))) // always optimize this function.
void calculateInitialMasksForBuffer(uint8_t bufferIndex)
{
	uint32_t * const masks = gInitialMasks[bufferIndex];
	const uint8_t * const levels = gLevel[bufferIndex];

	// Phase 1: record which LED mask bits transition off within the initial range.
	std::memset(masks, 0, sizeof(uint32_t) * cInitialLedMaskCount);
	uint32_t activeMask = 0;
	for (uint8_t ledIndex = 0; ledIndex < cLedCount; ++ledIndex) {
		const uint8_t lv = levels[ledIndex];
		if (lv > 0) {
			activeMask |= cLedMasks[ledIndex]; // LED starts active
			if (lv < cInitialLedMaskCount) {
				masks[lv] |= cLedMasks[ledIndex]; // turns off at maskIndex == lv
			}
			// lv >= cInitialLedMaskCount: stays active through all initial steps
		}
		// lv == 0: never active
	}

	// Phase 2: walk the initial levels, draining activeMask as LEDs turn off.
	for (uint8_t maskIndex = 0; maskIndex < cInitialLedMaskCount; ++maskIndex) {
		activeMask &= ~masks[maskIndex]; // remove LEDs transitioning at this level
		masks[maskIndex] = ((~activeMask) & cPortMaskLed); // write final output
	}
}


void initialize()
{
	// Clear the level buffers.
	std::memset(gLevel, 0, sizeof(gLevel));
	// Prepare the initial masks for the first (currently displayed) buffer.
	calculateInitialMasksForBuffer(0);

	// Configure all LED pins as outputs.
	PORT->Group[0].DIR.reg |= cPortMaskLed;
	// Set all LED pins to high to turn the LEDs off.
	PORT->Group[0].OUTSET.reg = cPortMaskLed;

	// Enable power for counter TC0
	PM->APBCMASK.bit.TC0_ = true;
	// Send the main clock to the counter.
	GCLK->CLKCTRL.reg =
		GCLK_CLKCTRL_ID_TC0_TC1 |
		GCLK_CLKCTRL_GEN_GCLK0 |
		GCLK_CLKCTRL_CLKEN;
	while (GCLK->STATUS.bit.SYNCBUSY) {}; // Wait for synchronization
	// Configure the counter
	TC0->COUNT16.CTRLA.reg =
		TC_CTRLA_PRESCALER_DIV8 |
		TC_CTRLA_WAVEGEN_MFRQ |
		TC_CTRLA_MODE_COUNT16;
	while (TC0->COUNT16.STATUS.bit.SYNCBUSY) {};
	// Configure the CC0 value
	TC0->COUNT16.CC[0].reg = 375; // Initial counter value.
	while (TC0->COUNT16.STATUS.bit.SYNCBUSY) {};
	// Enable interrupt on overflow.
	TC0->COUNT16.INTENSET.bit.OVF = true;
	while (TC0->COUNT16.STATUS.bit.SYNCBUSY) {};

	// Enable the interrupt for TC0 with priority 1 (one lower than the rest).
	NVIC_SetPriority(TC0_IRQn, 1);
	NVIC_EnableIRQ(TC0_IRQn);

	// Enable the counter.
	TC0->COUNT16.CTRLA.bit.ENABLE = true;
	while (TC0->COUNT16.STATUS.bit.SYNCBUSY) {};
}


void setAllLedLevels(uint8_t level)
{
	for (uint8_t i = 0; i < cLedCount; ++i) {
		setLedLevel(i, level);
	}
}


void setLedLevel(uint8_t ledIndex, uint8_t level)
{
	if (level > cMaximumLevel) {
		level = cMaximumLevel;
	}
	gLevel[gDisplayedBufferIndex^1][ledIndex] = level;
}


void synchronizeAndShow()
{
	// Prepare the initial masks for the new buffer.
	const uint8_t targetBuffer = (gDisplayedBufferIndex^1);
	calculateInitialMasksForBuffer(targetBuffer);
	// If we already are at the frame boundary, skip a frame.
	if ((gFrameCounter&0b111) == 0) {
		while ((gFrameCounter&0b111) == 0) {}; // wait
	}
	// Wait for the frame boundary.
	while ((gFrameCounter&0b111)!=0) {}; // wait
	gDisplayedBufferIndex = targetBuffer; // flip the buffer.
	// Copy the current levels back to the new back buffer.
	std::memcpy(gLevel[gDisplayedBufferIndex^1], gLevel[gDisplayedBufferIndex], sizeof(uint8_t)*cLedCount);
	// Toggle trace output B if this is the first frame.
	if (cTraceOutputSource == TraceOutputSource::FrameCalculationTime) {
		Hardware::toggleTraceOutputB();
	}
}


void activateTestPattern()
{
	// Set all LEDs to half brightness as a visual test.
	std::memset(gLevel, cMaximumLevel / 2, sizeof(gLevel));
	gDisplayedBufferIndex = 0;
	calculateInitialMasksForBuffer(0);
}


/// The interrupt function called from the interrupt handler.
///
__attribute__((optimize(3))) // always optimize this function.
void onInterrupt()
{
	// Handle the trace outputs.
	if (cTraceOutputSource == TraceOutputSource::DisplayInterruptTime) {
		Hardware::setTraceOutputA();
		if (gPwmCounter == 0) {
			Hardware::setTraceOutputB();
		}
	}
	// Prepare a copy of the PWM counter value.
	const auto currentPwmValue = gPwmCounter;
	// Cache the displayed buffer index (volatile — read once).
	const auto displayedIndex = gDisplayedBufferIndex;
	// The current state of the IO lines without the LEDs.
	const uint32_t portState = (PORT_IOBUS->Group[0].OUT.reg & (~cPortMaskLed));
	// Check for the special case of the first PWM values.
	if (currentPwmValue == 0) {
		// Commit CC[0] now, while the timer count is still 0. The initial sequence
		// takes ~63 μs but cTimingValues[0] = 250 ticks = 41.7 μs, so the timer
		// overflows during this ISR — CC[0] must be written and synced before that
		// happens, which is why this write stays at the top with the SYNCBUSY poll.
		TC0->COUNT16.CC[0].reg = cTimingValues[0];
		while (TC0->COUNT16.STATUS.bit.SYNCBUSY) {};
		// Display all initial masks.
		PORT_IOBUS->Group[0].OUT.reg = portState | gInitialMasks[displayedIndex][0];
		PORT_IOBUS->Group[0].OUT.reg = portState | gInitialMasks[displayedIndex][1];
		__NOP();
		__NOP();
		__NOP();
		PORT_IOBUS->Group[0].OUT.reg = portState | gInitialMasks[displayedIndex][2];
		for (uint8_t i = 3; i < cInitialLedMaskCount; ++i) {
			Helper::delayNop(cInitialTimingValues[i]);
			PORT_IOBUS->Group[0].OUT.reg = portState | gInitialMasks[displayedIndex][i];
		}
		// Update the PWM counter to the first regular step.
		gPwmCounter = cInitialLedMaskCount;
	} else {
		// Compute the PORT mask on-the-fly from the current level data.
		// At 48 MHz with ~3000 cycles/interrupt this loop (~90 cycles) is negligible.
		uint32_t activeMask = 0;
		const uint8_t * const lvl = gLevel[displayedIndex];
		for (uint8_t i = 0; i < cLedCount; ++i) {
			if (lvl[i] > currentPwmValue) activeMask |= cLedMasks[i];
		}
		PORT_IOBUS->Group[0].OUT.reg = portState | (~activeMask & cPortMaskLed);
		// Increase the PWM counter for the next call.
		++gPwmCounter;
		if (gPwmCounter>=cMaximumLevel) {
			gPwmCounter = 0;
			++gFrameCounter;
		}
		// Preload CC[0] for the next interval at the end of the ISR rather than
		// the start. The next ISR fires at cTimingValues[currentPwmValue] ticks from
		// now (≥20 μs for step 12, up to 200 μs for step 63). SYNCBUSY resolves in
		// ≤2 peripheral cycles (~333 ns), so it always completes during the idle gap —
		// no polling loop needed.
		TC0->COUNT16.CC[0].reg = cTimingValues[currentPwmValue];
	}
	// Handle the trace outputs.
	if (cTraceOutputSource == TraceOutputSource::DisplayInterruptTime) {
		Hardware::clearTraceOutputA();
		Hardware::clearTraceOutputB();
	}
	// Clear the interrupt (again).
	TC0->COUNT16.INTFLAG.bit.OVF = true;
}


}


/// Implement the interrupt handler for the counter TC0
///
__attribute__((optimize(3))) // always optimize this function.
void TC0_Handler()
{
	// Call our interrupt handler.
	Display::onInterrupt();
}
