// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pwd.h>
#include <security/pam_appl.h>
#include <sys/mman.h>
#include <unistd.h>

static int converse(int count, const pam_message **questions, pam_response **answers, void *password)
{
    auto *r = static_cast<pam_response *>(std::calloc(count, sizeof(pam_response)));
    if (!r)
        return PAM_BUF_ERR;
    for (int i = 0; i < count; ++i) {
        if (questions[i]->msg_style == PAM_PROMPT_ECHO_OFF) {
            r[i].resp = strdup(static_cast<const char *>(password)); // PAM erases and frees it
        } else if (questions[i]->msg_style != PAM_PROMPT_ECHO_ON) {
            std::puts(questions[i]->msg);
            std::fflush(stdout);
        }
    }
    *answers = r;
    return PAM_SUCCESS;
}

// PAM tells only after about two seconds that a password was wrong, so that nobody can try many of them. The lock screen has a pause of
// its own for that, which comes after a few passwords.
static void noPause(int, unsigned, void *) { }

int checkPassword()
{
    static char password[1025];
    mlock(password, sizeof password);
    size_t length = 0;
    for (ssize_t n; length < sizeof password - 1 && (n = read(STDIN_FILENO, password + length, sizeof password - 1 - length)) > 0;)
        length += size_t(n);

    const pam_conv conversation{converse, password};
    pam_handle_t *pam = nullptr;
    const passwd *user = getpwuid(getuid());
    int result = user ? pam_start("labw10-lock", user->pw_name, &conversation, &pam) : PAM_USER_UNKNOWN;
    if (result == PAM_SUCCESS) {
        pam_set_item(pam, PAM_FAIL_DELAY, reinterpret_cast<const void *>(&noPause));
        result = pam_authenticate(pam, 0);
        if (result == PAM_SUCCESS)
            pam_setcred(pam, PAM_REFRESH_CRED);
        pam_end(pam, result);
    }
    explicit_bzero(password, sizeof password);
    return result == PAM_SUCCESS ? rightPassword : 1;
}
