// SPDX-License-Identifier: GPL-2.0-only
// Only for VMware. Before it draws, the window manager waits for a "done" signal of the virtual graphics card. The driver in
// Linux 6.12 can lose that signal while several programs use the card. Then the whole desktop would stand still for good. But
// whenever a program waits for a job of its own, the driver looks at the jobs of all others too. So this program sends an empty job
// and waits for it, twice a second.
// labw10-session starts it, just before it turns into the window manager. So that is its parent, and both end together.
#include <drm/vmwgfx_drm.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int open_card(void)
{
	for (int i = 128; i < 144; i++) {
		char path[64], driver[256];
		snprintf(path, sizeof(path), "/sys/class/drm/renderD%d/device/driver", i);
		ssize_t n = readlink(path, driver, sizeof(driver) - 1);
		if (n <= 0)
			continue;
		driver[n] = 0;
		if (!strstr(driver, "vmwgfx"))
			continue;
		snprintf(path, sizeof(path), "/dev/dri/renderD%d", i);
		return open(path, O_RDWR | O_CLOEXEC);
	}
	return -1;
}

static int empty_job(int card)
{
	const uint64_t nothing = 0;
	struct drm_vmw_fence_rep signal = {.error = -EFAULT};
	struct drm_vmw_execbuf_arg job = {
		.commands = (uintptr_t)&nothing,
		.fence_rep = (uintptr_t)&signal,
		.version = DRM_VMW_EXECBUF_VERSION,
		.context_handle = (uint32_t)-1,
		.imported_fence_fd = -1,
	};
	if (ioctl(card, DRM_IOW(DRM_COMMAND_BASE + DRM_VMW_EXECBUF, struct drm_vmw_execbuf_arg), &job) || signal.error)
		return -1;
	struct drm_vmw_fence_wait_arg wait = {.handle = signal.handle, .timeout_us = 100000, .flags = DRM_VMW_FENCE_FLAG_EXEC};
	ioctl(card, DRM_IOWR(DRM_COMMAND_BASE + DRM_VMW_FENCE_WAIT, struct drm_vmw_fence_wait_arg), &wait);
	struct drm_vmw_fence_arg done = {.handle = signal.handle};
	return ioctl(card, DRM_IOW(DRM_COMMAND_BASE + DRM_VMW_FENCE_UNREF, struct drm_vmw_fence_arg), &done);
}

int main(void)
{
	const pid_t labwc = getppid();
	const int card = open_card();
	if (card < 0)
		return 1;
	int failed = 0;
	while (getppid() == labwc && failed < 10) { // it fails with 3D switched off in VMware; then nobody waits for it either
		failed = empty_job(card) ? failed + 1 : 0;
		usleep(500000);
	}
	return failed != 0;
}
