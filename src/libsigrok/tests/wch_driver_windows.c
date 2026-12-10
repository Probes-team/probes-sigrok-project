/*
 * This file is part of the libsigrok project.
 *
 * Copyright (C) 2026 Q2H2
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <config.h>
#include <check.h>

#include "lib.h"
#include "hardware/wch-ch32h417/wch_driver_windows.h"

START_TEST(test_install_state_mapping)
{
	ck_assert(!wch_driver_state_requires_install(WCH_DRIVER_NO_DEVICE));
	ck_assert(!wch_driver_state_requires_install(WCH_DRIVER_READY));
	ck_assert(wch_driver_state_requires_install(WCH_DRIVER_MISSING));
	ck_assert(wch_driver_state_requires_install(WCH_DRIVER_OTHER));
	ck_assert(wch_driver_state_requires_install(WCH_DRIVER_ERROR));
}
END_TEST

START_TEST(test_install_report_mapping)
{
	ck_assert(wch_driver_outcome_requires_report(
		WCH_INSTALL_USER_CANCELLED, WCH_DRIVER_MISSING));
	ck_assert(wch_driver_outcome_requires_report(
		WCH_INSTALL_START_FAILED, WCH_DRIVER_ERROR));
	ck_assert(wch_driver_outcome_requires_report(
		WCH_INSTALL_TIMEOUT, WCH_DRIVER_OTHER));
	ck_assert(wch_driver_outcome_requires_report(
		WCH_INSTALL_HELPER_FAILED, WCH_DRIVER_MISSING));
	ck_assert(wch_driver_outcome_requires_report(
		WCH_INSTALL_OK, WCH_DRIVER_MISSING));
	ck_assert(!wch_driver_outcome_requires_report(
		WCH_INSTALL_HELPER_FAILED, WCH_DRIVER_READY));
	ck_assert(!wch_driver_outcome_requires_report(
		WCH_INSTALL_ALREADY_ATTEMPTED, WCH_DRIVER_OTHER));
}
END_TEST

Suite *suite_wch_driver_windows(void)
{
	Suite *s;
	TCase *tc;

	s = suite_create("wch-driver-windows");
	tc = tcase_create("state-machine");
	tcase_add_test(tc, test_install_state_mapping);
	tcase_add_test(tc, test_install_report_mapping);
	suite_add_tcase(s, tc);

	return s;
}
