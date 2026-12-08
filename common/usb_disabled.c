#include "usb_diag.h"
#include "usb_manual.h"
/* PA11/PA12 belong exclusively to FDCAN in the CAN build. Keep the existing
 * SWD diagnostics symbols without linking or initializing the USB peripheral. */
volatile uint32_t diag_rx_dropped,diag_last_hal_status,diag_reset_flags;
volatile uint32_t diag_usb_status=HAL_ERROR;
volatile uint8_t usb_auto_running;
HAL_StatusTypeDef usb_diag_init(void) {return HAL_ERROR;}
void usb_diag_poll(void) { }
void usb_manual_poll(void) { }
void usb_auto_poll(void) { }
