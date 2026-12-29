// SPDX-License-Identifier: GPL-2.0-or-later
// A PAM module for the login screen. It has two jobs:
// PAM tells only after two or three seconds that a password was wrong, so that nobody can try many of them. Windows tells it at once. This
// takes the pause away, and the login screen makes one of its own after a few passwords.
// After the right password it starts the services of the user, see labw10-start-services.
#define _GNU_SOURCE
#include <errno.h>
#include <security/pam_modules.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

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

// greetd calls this only if the password is right and the user may sign in
int pam_sm_setcred(pam_handle_t *pam, int flags, int count, const char **words)
{
	(void)count;
	(void)words;
	const void *user = NULL;
	if (!(flags & PAM_ESTABLISH_CRED) || pam_get_item(pam, PAM_USER, &user) != PAM_SUCCESS || !user)
		return PAM_IGNORE;
	char *command[] = {LABW10_START_SERVICES, (char *)user, NULL}, *environment[] = {NULL};
	posix_spawn_file_actions_t files;
	posix_spawn_file_actions_init(&files);
	posix_spawn_file_actions_addclosefrom_np(&files, STDERR_FILENO + 1);
	pid_t child;
	if (posix_spawn(&child, command[0], &files, NULL, command, environment) == 0)
		while (waitpid(child, NULL, 0) < 0 && errno == EINTR) { }
	posix_spawn_file_actions_destroy(&files);
	return PAM_IGNORE;
}
