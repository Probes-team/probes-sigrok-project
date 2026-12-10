#include <config.h>
#include "wch_driver_windows.h"

#include <libsigrok/libsigrok.h>
#include "libsigrok-internal.h"

#define LOG_PREFIX "wch-ch32h417"

static void set_outcome(struct wch_install_outcome *outcome,
	enum wch_install_result result, uint32_t win32_error,
	uint32_t helper_exit_code)
{
	if (!outcome)
		return;
	outcome->result = result;
	outcome->win32_error = win32_error;
	outcome->helper_exit_code = helper_exit_code;
}

#if defined(_WIN32)

#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <shellapi.h>
#include <wchar.h>

#define WCH_HARDWARE_ID L"USB\\VID_1A86&PID_5537"
#define WCH_SERVICE L"CH375_A64"
#define WCH_INSTALL_TIMEOUT_MS 120000
#define WCH_REPROBE_TIMEOUT_MS 10000
#define WCH_REPROBE_INTERVAL_MS 500

static int install_attempted;
static int issue_reported;

static int hardware_id_matches(const wchar_t *hardware_id)
{
	size_t prefix_length = wcslen(WCH_HARDWARE_ID);

	return _wcsnicmp(hardware_id, WCH_HARDWARE_ID, prefix_length) == 0 &&
		(hardware_id[prefix_length] == L'\0' ||
		 hardware_id[prefix_length] == L'&' ||
		 hardware_id[prefix_length] == L'\\');
}

static int get_property(HDEVINFO info, SP_DEVINFO_DATA *device,
	DWORD property, wchar_t *buffer, DWORD buffer_size)
{
	DWORD data_type;
	DWORD required;

	return SetupDiGetDeviceRegistryPropertyW(info, device, property,
		&data_type, (BYTE *)buffer, buffer_size * sizeof(*buffer), &required);
}

enum wch_driver_state wch_driver_probe(void)
{
	HDEVINFO info;
	SP_DEVINFO_DATA device;
	DWORD index;
	int found = 0;
	enum wch_driver_state state = WCH_DRIVER_NO_DEVICE;

	info = SetupDiGetClassDevsW(NULL, L"USB", NULL,
		DIGCF_PRESENT | DIGCF_ALLCLASSES);
	if (info == INVALID_HANDLE_VALUE) {
		sr_warn("WCH PnP enumeration failed (%lu).", GetLastError());
		return WCH_DRIVER_ERROR;
	}

	for (index = 0; ; index++) {
		wchar_t hardware_ids[4096];
		wchar_t service[256];
		DEVINST devnode;
		ULONG status = 0;
		ULONG problem = 0;
		CONFIGRET cr;
		wchar_t *id;

		ZeroMemory(&device, sizeof(device));
		device.cbSize = sizeof(device);
		if (!SetupDiEnumDeviceInfo(info, index, &device)) {
			if (GetLastError() == ERROR_NO_MORE_ITEMS)
				break;
			sr_warn("WCH PnP device enumeration failed (%lu).", GetLastError());
			state = WCH_DRIVER_ERROR;
			break;
		}
		ZeroMemory(hardware_ids, sizeof(hardware_ids));
		if (!get_property(info, &device, SPDRP_HARDWAREID, hardware_ids,
			ARRAY_SIZE(hardware_ids)))
			continue;
		for (id = hardware_ids; *id; id += wcslen(id) + 1) {
			if (hardware_id_matches(id))
				break;
		}
		if (!*id)
			continue;

		found = 1;
		service[0] = L'\0';
		(void)get_property(info, &device, SPDRP_SERVICE, service,
			ARRAY_SIZE(service));
		if (!service[0]) {
			state = WCH_DRIVER_MISSING;
			sr_info("WCH CH375 device is present without a function driver.");
			break;
		}
		devnode = device.DevInst;
		cr = CM_Get_DevNode_Status(&status, &problem, devnode, 0);
		if (cr != CR_SUCCESS) {
			sr_warn("WCH PnP status query failed (0x%lx).", (unsigned long)cr);
			state = WCH_DRIVER_ERROR;
			break;
		}
		if (problem != 0) {
			sr_warn("WCH device has ConfigMgr problem code %lu.", problem);
			state = WCH_DRIVER_ERROR;
			break;
		}
		if (_wcsicmp(service, WCH_SERVICE) == 0) {
			state = WCH_DRIVER_READY;
			sr_dbg("WCH CH375 device is bound to %ls.", WCH_SERVICE);
		} else {
			sr_warn("WCH device is bound to service %ls; preparing automatic replacement.",
				service);
			state = WCH_DRIVER_OTHER;
		}
		break;
	}

	SetupDiDestroyDeviceInfoList(info);
	return found ? state : WCH_DRIVER_NO_DEVICE;
}

enum wch_install_result wch_driver_install(struct wch_install_outcome *outcome)
{
	SHELLEXECUTEINFOW execute_info;
	wchar_t helper_path[MAX_PATH];
	wchar_t package_root[MAX_PATH];
	wchar_t *separator;
	DWORD length;
	DWORD exit_code = 0;
	BOOL result;

	set_outcome(outcome, WCH_INSTALL_INTERNAL_ERROR, 0, 0);
	if (install_attempted) {
		sr_warn("WCH driver installation was already attempted in this process.");
		set_outcome(outcome, WCH_INSTALL_ALREADY_ATTEMPTED, 0, 0);
		return outcome->result;
	}
	install_attempted = 1;

	length = GetModuleFileNameW(NULL, helper_path, ARRAY_SIZE(helper_path));
	if (length == 0 || length >= ARRAY_SIZE(helper_path)) {
		set_outcome(outcome, WCH_INSTALL_INTERNAL_ERROR, GetLastError(), 0);
		sr_err("Unable to resolve Sigrok executable path for WCH driver install.");
		return outcome->result;
	}
	separator = wcsrchr(helper_path, L'\\');
	if (!separator) {
		set_outcome(outcome, WCH_INSTALL_INTERNAL_ERROR, ERROR_BAD_PATHNAME, 0);
		sr_err("Sigrok executable path has no directory.");
		return outcome->result;
	}
	separator[1] = L'\0';
	wcsncpy(package_root, helper_path, ARRAY_SIZE(package_root));
	package_root[ARRAY_SIZE(package_root) - 1] = L'\0';
	if (wcslen(helper_path) + wcslen(L"wch-driver-installer.exe") >=
		ARRAY_SIZE(helper_path)) {
		set_outcome(outcome, WCH_INSTALL_INTERNAL_ERROR, ERROR_BUFFER_OVERFLOW, 0);
		sr_err("WCH driver installer path is too long.");
		return outcome->result;
	}
	wcscat(helper_path, L"wch-driver-installer.exe");

	ZeroMemory(&execute_info, sizeof(execute_info));
	execute_info.cbSize = sizeof(execute_info);
	execute_info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
	execute_info.lpVerb = L"runas";
	execute_info.lpFile = helper_path;
	execute_info.lpParameters = L"wch-ch375-x64";
	execute_info.lpDirectory = package_root;
	result = ShellExecuteExW(&execute_info);
	if (!result) {
		DWORD error = GetLastError();

		if (error == ERROR_CANCELLED) {
			set_outcome(outcome, WCH_INSTALL_USER_CANCELLED, error, 0);
			sr_warn("WCH driver installation was cancelled by the user.");
		} else {
			set_outcome(outcome, WCH_INSTALL_START_FAILED, error, 0);
			sr_err("Failed to start WCH driver installer (%lu).", error);
		}
		return outcome->result;
	}
	if (!execute_info.hProcess) {
		set_outcome(outcome, WCH_INSTALL_INTERNAL_ERROR, ERROR_INVALID_HANDLE, 0);
		sr_err("WCH driver installer returned no process handle.");
		return outcome->result;
	}
	if (WaitForSingleObject(execute_info.hProcess, WCH_INSTALL_TIMEOUT_MS) !=
		WAIT_OBJECT_0) {
		set_outcome(outcome, WCH_INSTALL_TIMEOUT, 0, 0);
		sr_err("WCH driver installer timed out.");
		CloseHandle(execute_info.hProcess);
		return outcome->result;
	}
	if (!GetExitCodeProcess(execute_info.hProcess, &exit_code)) {
		DWORD error = GetLastError();

		set_outcome(outcome, WCH_INSTALL_INTERNAL_ERROR, error, 0);
		sr_err("Unable to read WCH driver installer exit code (%lu).", error);
		CloseHandle(execute_info.hProcess);
		return outcome->result;
	}
	CloseHandle(execute_info.hProcess);
	if (exit_code != 0) {
		set_outcome(outcome, WCH_INSTALL_HELPER_FAILED, 0, exit_code);
		sr_dbg("WCH driver installer helper exited with code %lu; "
			"the final PnP probe will decide whether installation succeeded.",
			exit_code);
		return outcome->result;
	}
	set_outcome(outcome, WCH_INSTALL_OK, 0, 0);
	return outcome->result;
}

static enum wch_driver_state wait_for_ready(void)
{
	DWORD started = GetTickCount();
	enum wch_driver_state state;

	for (;;) {
		state = wch_driver_probe();
		if (state == WCH_DRIVER_READY)
			return state;
		if (GetTickCount() - started >= WCH_REPROBE_TIMEOUT_MS)
			return state;
		Sleep(WCH_REPROBE_INTERVAL_MS);
	}
}

void wch_driver_report_install_issue(enum wch_driver_state initial_state,
	enum wch_driver_state final_state,
	const struct wch_install_outcome *outcome)
{
	wchar_t message[512];

	if (!wch_driver_outcome_requires_report(outcome->result, final_state) ||
		issue_reported)
		return;
	issue_reported = 1;
	message[0] = L'\0';

	switch (outcome->result) {
	case WCH_INSTALL_USER_CANCELLED:
		wcsncpy(message,
			L"WCH logic analyzer driver installation needs administrator "
			L"authorization. The request was cancelled.",
			ARRAY_SIZE(message));
		break;
	case WCH_INSTALL_START_FAILED:
		_snwprintf(message, ARRAY_SIZE(message),
			L"Unable to start the WCH driver installer. Windows error: %lu.",
			(unsigned long)outcome->win32_error);
		break;
	case WCH_INSTALL_TIMEOUT:
		wcsncpy(message,
			L"WCH driver installation timed out. Reconnect the device and "
			L"scan again.",
			ARRAY_SIZE(message));
		break;
	case WCH_INSTALL_HELPER_FAILED:
		_snwprintf(message, ARRAY_SIZE(message),
			L"WCH driver installation did not complete. Installer exit code: %lu.",
			(unsigned long)outcome->helper_exit_code);
		break;
	default:
		switch (final_state) {
		case WCH_DRIVER_OTHER:
			wcsncpy(message,
				L"The WCH logic analyzer is still bound to another driver. "
				L"Automatic switching to the Probes WCH driver did not complete.",
				ARRAY_SIZE(message));
			break;
		case WCH_DRIVER_ERROR:
			wcsncpy(message,
				L"The WCH logic analyzer still has a driver error. "
				L"Automatic repair did not complete. Check Device Manager.",
				ARRAY_SIZE(message));
			break;
		case WCH_DRIVER_NO_DEVICE:
			wcsncpy(message,
				L"The WCH logic analyzer is no longer available. Reconnect it "
				L"and scan again.",
				ARRAY_SIZE(message));
			break;
		default:
			if (initial_state == WCH_DRIVER_OTHER) {
				wcsncpy(message,
					L"The WCH logic analyzer is still using another driver. "
					L"Reconnect the device or restart Windows, then scan again.",
					ARRAY_SIZE(message));
			} else if (initial_state == WCH_DRIVER_ERROR) {
				wcsncpy(message,
					L"The WCH logic analyzer driver state is still invalid. "
					L"Reconnect the device or restart Windows, then scan again.",
					ARRAY_SIZE(message));
			} else {
				wcsncpy(message,
					L"The WCH driver installer finished, but the device is not "
					L"ready. Reconnect the device or restart Windows, then scan again.",
					ARRAY_SIZE(message));
			}
			break;
		}
		break;
	}
	message[ARRAY_SIZE(message) - 1] = L'\0';
	(void)MessageBoxW(NULL, message, L"Probes WCH Driver",
		MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
}

enum wch_driver_state wch_driver_recover(enum wch_driver_state initial_state)
{
	struct wch_install_outcome outcome;
	enum wch_driver_state final_state;

	if (!wch_driver_state_requires_install(initial_state))
		return initial_state;
	outcome.result = WCH_INSTALL_INTERNAL_ERROR;
	outcome.win32_error = 0;
	outcome.helper_exit_code = 0;
	(void)wch_driver_install(&outcome);
	if (outcome.result == WCH_INSTALL_ALREADY_ATTEMPTED)
		return wch_driver_probe();
	switch (outcome.result) {
	case WCH_INSTALL_USER_CANCELLED:
	case WCH_INSTALL_START_FAILED:
	case WCH_INSTALL_INTERNAL_ERROR:
		final_state = wch_driver_probe();
		break;
	default:
		final_state = wait_for_ready();
		break;
	}
	wch_driver_report_install_issue(initial_state, final_state, &outcome);
	return final_state;
}

#else

enum wch_driver_state wch_driver_probe(void)
{
	return WCH_DRIVER_READY;
}

enum wch_install_result wch_driver_install(struct wch_install_outcome *outcome)
{
	set_outcome(outcome, WCH_INSTALL_INTERNAL_ERROR, 0, 0);
	return outcome->result;
}

enum wch_driver_state wch_driver_recover(enum wch_driver_state initial_state)
{
	return initial_state;
}

void wch_driver_report_install_issue(enum wch_driver_state initial_state,
	enum wch_driver_state final_state,
	const struct wch_install_outcome *outcome)
{
	(void)initial_state;
	(void)final_state;
	(void)outcome;
}

#endif

int wch_driver_state_requires_install(enum wch_driver_state state)
{
	return state == WCH_DRIVER_MISSING ||
		state == WCH_DRIVER_OTHER ||
		state == WCH_DRIVER_ERROR;
}

int wch_driver_outcome_requires_report(enum wch_install_result result,
	enum wch_driver_state final_state)
{
	if (final_state == WCH_DRIVER_READY)
		return 0;
	if (result == WCH_INSTALL_ALREADY_ATTEMPTED)
		return 0;
	return 1;
}
