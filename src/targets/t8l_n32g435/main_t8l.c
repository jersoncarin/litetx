/* Entry point for the RadioMaster T8L (N32G435).
 * LiteTX — "Keep it simple!" */

#include "../../core/include/litetx_core.h"
#include "target_t8l_n32g435.h"

static ltx_core_t g_ltx_core;

int main(void)
{
    const ltx_hal_t *hal = ltx_target_t8l_n32g435_get_hal();
    ltx_core_init(&g_ltx_core, hal);

    uint32_t last_ms = hal->millis();
    for (;;) {
        ltx_core_rc_service(&g_ltx_core);
        uint32_t now_ms = hal->millis();
        uint16_t dt_ms = (uint16_t)(now_ms - last_ms);
        if (dt_ms > 0) {
            last_ms = now_ms;
            ltx_core_tick(&g_ltx_core, dt_ms);
        }
        n32_service();
    }
}
