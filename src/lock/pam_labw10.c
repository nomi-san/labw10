// SPDX-License-Identifier: GPL-2.0-or-later
// A PAM module for the login screen. PAM tells only after two or three seconds that a password was wrong, so that nobody can try many of
// them. Windows tells it at once. This takes the pause away, and the login screen makes one of its own after a few passwords.
#include <security/pam_modules.h>

static void none(int result, unsigned pause, void *data)
{
	(void)result;
	(void)pause;
	(void)data;
}

int pam_sm_authenticate(pam_handle_t *pam, int flags, int count, const char **words)
{
	(void)flags;
	(void)count;
	(void)words;
	pam_set_item(pam, PAM_FAIL_DELAY, (const void *)none);
	return PAM_IGNORE;
}

int pam_sm_setcred(pam_handle_t *pam, int flags, int count, const char **words)
{
	(void)pam;
	(void)flags;
	(void)count;
	(void)words;
	return PAM_IGNORE;
}
