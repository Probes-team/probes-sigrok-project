/* Windows PnP inspection and CH375 driver installation helpers. */
#ifndef LIBSIGROK_WCH_DRIVER_WINDOWS_H
#define LIBSIGROK_WCH_DRIVER_WINDOWS_H

#include <stdint.h>

enum wch_driver_state {
	WCH_DRIVER_NO_DEVICE = 0,
	WCH_DRIVER_READY,
	WCH_DRIVER_MISSING,
	WCH_DRIVER_OTHER,
	WCH_DRIVER_ERROR,
};

enum wch_install_result {
	WCH_INSTALL_OK = 0,
	WCH_INSTALL_USER_CANCELLED,
	WCH_INSTALL_START_FAILED,
	WCH_INSTALL_TIMEOUT,
	WCH_INSTALL_HELPER_FAILED,
	WCH_INSTALL_NOT_READY,
	WCH_INSTALL_INTERNAL_ERROR,
	WCH_INSTALL_ALREADY_ATTEMPTED,
};

struct wch_install_outcome {
	enum wch_install_result result;
	uint32_t win32_error;
	uint32_t helper_exit_code;
};

enum wch_driver_state wch_driver_probe(void);
enum wch_install_result wch_driver_install(struct wch_install_outcome *outcome);
enum wch_driver_state wch_driver_recover(enum wch_driver_state initial_state);
int wch_driver_state_requires_install(enum wch_driver_state state);
int wch_driver_outcome_requires_report(enum wch_install_result result,
	enum wch_driver_state final_state);
void wch_driver_report_install_issue(enum wch_driver_state initial_state,
	enum wch_driver_state final_state,
	const struct wch_install_outcome *outcome);

#endif
