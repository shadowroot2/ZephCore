/*
 * SPDX-License-Identifier: MIT
 *
 * sys_poweroff() for the RP2040, which Zephyr does not implement: the chip
 * has no System OFF. The closest is DORMANT: the crystal oscillator stops
 * and with it every clock; only a GPIO wake event or the RUN pin / a power
 * cycle brings it back. No GPIO wake is armed here, so power-on is RUN or
 * replugging the supply. Draws far more than nRF52 System OFF (hundreds of
 * µA), but it ends the drain an auto-shutdown protects the cell from.
 *
 * zephcore_power_off() has already parked the board (LoRa in reset, rails
 * off); GPIO outputs keep their level through DORMANT.
 */

#include <zephyr/sys/poweroff.h>
#include <zephyr/toolchain.h>

#include <hardware/regs/clocks.h>
#include <hardware/regs/pll.h>
#include <hardware/regs/rosc.h>
#include <hardware/regs/xosc.h>
#include <hardware/structs/clocks.h>
#include <hardware/structs/io_bank0.h>
#include <hardware/structs/pll.h>
#include <hardware/structs/rosc.h>
#include <hardware/structs/xosc.h>

FUNC_NORETURN void z_sys_poweroff(void)
{
	/* Nothing may wake DORMANT. */
	for (int i = 0; i < 4; i++) {
		io_bank0_hw->dormant_wake_irq_ctrl.inte[i] = 0;
	}

	/* clk_ref from the crystal, undivided; clk_sys from clk_ref. */
	clocks_hw->clk[clk_ref].div = 1u << CLOCKS_CLK_REF_DIV_INT_LSB;
	clocks_hw->clk[clk_ref].ctrl = (clocks_hw->clk[clk_ref].ctrl & ~CLOCKS_CLK_REF_CTRL_SRC_BITS) |
				       CLOCKS_CLK_REF_CTRL_SRC_VALUE_XOSC_CLKSRC;
	while (!(clocks_hw->clk[clk_ref].selected & (1u << CLOCKS_CLK_REF_CTRL_SRC_VALUE_XOSC_CLKSRC))) {
	}
	clocks_hw->clk[clk_sys].ctrl &= ~CLOCKS_CLK_SYS_CTRL_SRC_BITS;
	while (!(clocks_hw->clk[clk_sys].selected & 1u)) {
	}

	/* Everything else off: peripheral, USB, ADC, RTC and GPOUT clocks, both
	 * PLLs and the ring oscillator. */
	clocks_hw->clk[clk_peri].ctrl &= ~CLOCKS_CLK_PERI_CTRL_ENABLE_BITS;
	clocks_hw->clk[clk_usb].ctrl &= ~CLOCKS_CLK_USB_CTRL_ENABLE_BITS;
	clocks_hw->clk[clk_adc].ctrl &= ~CLOCKS_CLK_ADC_CTRL_ENABLE_BITS;
	clocks_hw->clk[clk_rtc].ctrl &= ~CLOCKS_CLK_RTC_CTRL_ENABLE_BITS;
	for (int i = clk_gpout0; i <= clk_gpout3; i++) {
		clocks_hw->clk[i].ctrl &= ~CLOCKS_CLK_GPOUT0_CTRL_ENABLE_BITS;
	}
	pll_sys_hw->pwr = PLL_PWR_BITS;
	pll_usb_hw->pwr = PLL_PWR_BITS;
	rosc_hw->ctrl = (rosc_hw->ctrl & ~ROSC_CTRL_ENABLE_BITS) |
			(ROSC_CTRL_ENABLE_VALUE_DISABLE << ROSC_CTRL_ENABLE_LSB);

	/* Stop the crystal: the core halts here and, with no wake armed,
	 * stays halted. */
	xosc_hw->dormant = XOSC_DORMANT_VALUE_DORMANT;

	for (;;) {
		__asm__ volatile("wfi");
	}
}
