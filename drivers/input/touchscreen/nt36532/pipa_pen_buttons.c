// SPDX-License-Identifier: GPL-2.0
/*
 * pipa (2026-11-20, BUGS 153): the two buttons of the Xiaomi Smart Pen, one press = one event.
 *
 * The pen sends each button press twice:
 * - through the display: NT36532 pen frames, only while the pen is in hover range. nt36xxx.c reports them as
 *   BTN_STYLUS (front, next to the tip) and BTN_STYLUS2 (back) inside the pen events, so drawing apps get the
 *   stylus buttons together with the pen position;
 * - over Bluetooth: uhid "Xiaomi Smart Pen Keyboard", KEY_PAGEDOWN (front) and KEY_PAGEUP (back), at any distance.
 *
 * This filter owns the Bluetooth keys (nothing else sees them):
 * - a press that starts while the display sees the pen is dropped: the display reports it;
 * - a press that starts with the pen away goes to the virtual device "pipa_pen_buttons". A short press (released
 *   before long_ms) gives KEY_PAGEDOWN/KEY_PAGEUP (far_mode 1, as on HyperOS) or BTN_STYLUS/BTN_STYLUS2
 *   (far_mode 2) or KEY_F21/KEY_F22 (far_mode 3, the ROM runs the chosen short-press actions; with double_ms > 0
 *   a second press within double_ms gives KEY_F19/KEY_F20 instead, the single press then comes after double_ms).
 *   A press held for
 *   long_ms gives KEY_F23 (front) / KEY_F24 (back) at that moment: the ROM
 *   (pen_keys.sh) runs the long-press actions (quick note, screenshot). nt36xxx.c does not report a button
 *   while its press belongs to this path, nor just after it (pipa_pen_display_buttons).
 * - far_mode 0: the Bluetooth keys are dropped (LineageOS behaviour: display only).
 * - a short press that is a stylus-button press (near the screen; away in far_mode 2) also gives KEY_F13 (front) /
 *   KEY_F14 (back): the ROM sends it to the OPPO apps as an OPPO pencil click (IPeManager PENCIL_DOUBLE_CLICK /
 *   PENCIL_SINGLE_CLICK: Notes switches pen and eraser). Apps that read stylus buttons are not changed.
 * - near_keys 1 (hi14, BUGS 166): a near press is also held as BTN_STYLUS/BTN_STYLUS2 on the virtual device for as
 *   long as the button is down. pipa_pen_buttons.kl maps them to STYLUS_BUTTON_PRIMARY/SECONDARY key events: apps
 *   that wait for those key events (StarNotes) worked up to v9.1, when the Bluetooth keys reached Android directly.
 * - hi15 (BUGS 169): a press is near when the display saw the pen in the last range_ms (800 ms; 150 ms in hi12-hi14
 *   counted a short lift between strokes as away). late_near 1: a far press becomes a near press (no page key, no long
 *   action, stylus button held) when the display sees the pen before long_ms: press, then bring the pen down to erase
 *   (hi12-hi14 wrote ink, then opened Quick Note at 380 ms). pp_disconnect releases a held stylus button.
 * - near_mode 1 (hi16, BUGS 170): a near press is the page key instead (KEY_PAGEDOWN front / KEY_PAGEUP back, held for
 *   the whole press, no stylus key, no OPPO click, no long action): the input of stock HyperOS, which has no pen .kl.
 *   Apps made for the Xiaomi pen (Notein, StarNote) read the page keys also near the screen. The display still reports
 *   its stylus buttons. The ROM sets near_mode per foreground app (Pipa Helper app list); a press keeps the mode it
 *   started with. near_mode 0 (default) = hi15.
 * HyperOS: MiuiStylusShortcutManager, LONG_PRESS_TIME_OUT 380 ms, long PAGE_UP = screenshot, long PAGE_DOWN =
 * quick note. Public pipa trees ignore the Bluetooth keys (LineageOS sm8250-common 3ea0dc949a).
 */
#include <linux/input.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/timer.h>
#include "pipa_pen_buttons.h"

static int far_mode = 1;
module_param(far_mode, int, 0644);
MODULE_PARM_DESC(far_mode, "pen away: 0 = buttons off, 1 = page down/up, 2 = stylus buttons, 3 = custom (F21/F22)");
static int long_ms = 500;
module_param(long_ms, int, 0644);
MODULE_PARM_DESC(long_ms, "hold time of a long press (ms; v9.3 default 500, HyperOS 380)");
static int double_ms;
module_param(double_ms, int, 0644);
MODULE_PARM_DESC(double_ms, "far_mode 3: wait this long for a second press (ms, 0 = no double press)");
static int near_keys = 1;
module_param(near_keys, int, 0644);
MODULE_PARM_DESC(near_keys, "pen near: also hold BTN_STYLUS/BTN_STYLUS2 on the virtual device while pressed (STYLUS_BUTTON key events for apps, as up to v9.1)");
static int near_mode;
module_param(near_mode, int, 0644);
MODULE_PARM_DESC(near_mode, "pen near: 0 = stylus buttons + OPPO click (default), 1 = page down/up held for the press, as HyperOS (hi16)");
static int range_ms = 800;
module_param(range_ms, int, 0644);
MODULE_PARM_DESC(range_ms, "the pen counts as near for this time after its last display frame (ms; hi15: 800, was 150)");
static int late_near = 1;
module_param(late_near, int, 0644);
MODULE_PARM_DESC(late_near, "a press that started with the pen away becomes a near press when the display sees the pen before the long press fires (hi15)");

enum { B_FRONT, B_BACK, B_NUM };
enum { ST_IDLE, ST_NEAR, ST_FAR, ST_FAR_LONG };

static const unsigned int bt_code[B_NUM] = { KEY_PAGEDOWN, KEY_PAGEUP };
static const unsigned int page_code[B_NUM] = { KEY_PAGEDOWN, KEY_PAGEUP };
static const unsigned int stylus_code[B_NUM] = { BTN_STYLUS, BTN_STYLUS2 };
static const unsigned int custom_code[B_NUM] = { KEY_F21, KEY_F22 };
static const unsigned int double_code[B_NUM] = { KEY_F19, KEY_F20 };
static const unsigned int long_code[B_NUM] = { KEY_F23, KEY_F24 };
static const unsigned int click_code[B_NUM] = { KEY_F13, KEY_F14 };

static DEFINE_SPINLOCK(pp_lock);
static unsigned long last_frame;
static bool seen_frame;
static int state[B_NUM];
static struct timer_list long_timer[B_NUM], dbl_timer[B_NUM];
static bool pend[B_NUM];   /* far_mode 3: a short press waits for a second one */
static bool near_down[B_NUM];   /* near press: the stylus key is held on the virtual device */
static bool page_down[B_NUM];   /* near press in near_mode 1: the page key is held on the virtual device */
static bool tail[B_NUM];   /* a press of the Bluetooth path ended: the display still shows it for a few frames */
static unsigned long t_down[B_NUM];
static struct input_dev *vdev;

/* start of a near press: hold the page key (near_mode 1, pen really near) or the stylus key (near_keys); pp_lock held */
static void near_hold(int b, bool page)
{
	if (!vdev)
		return;
	if (page) {
		if (!page_down[b]) {
			input_report_key(vdev, page_code[b], 1);
			input_sync(vdev);
			page_down[b] = true;
		}
	} else if (near_keys > 0 && !near_down[b]) {
		input_report_key(vdev, stylus_code[b], 1);
		input_sync(vdev);
		near_down[b] = true;
	}
}

/* end of a press: release what near_hold holds; returns true if it was a page key press; pp_lock held */
static bool near_release(int b)
{
	bool was_page = page_down[b];

	if (page_down[b]) {
		if (vdev) {
			input_report_key(vdev, page_code[b], 0);
			input_sync(vdev);
		}
		page_down[b] = false;
	}
	if (near_down[b]) {
		if (vdev) {
			input_report_key(vdev, stylus_code[b], 0);
			input_sync(vdev);
		}
		near_down[b] = false;
	}
	return was_page;
}

/* hi15: a far press (not yet long) whose pen reaches the display becomes a near press; pp_lock held */
static void late_to_near(int b)
{
	del_timer(&long_timer[b]);
	state[b] = ST_NEAR;
	near_hold(b, READ_ONCE(near_mode) == 1);   /* called from a display frame: the pen is near */
}

void pipa_pen_frame(void)
{
	unsigned long flags;
	int b;

	WRITE_ONCE(last_frame, jiffies);
	WRITE_ONCE(seen_frame, true);
	if (late_near <= 0 || (READ_ONCE(state[B_FRONT]) != ST_FAR && READ_ONCE(state[B_BACK]) != ST_FAR))
		return;   /* the usual case: one load per frame */
	spin_lock_irqsave(&pp_lock, flags);
	for (b = 0; b < B_NUM; b++)
		if (state[b] == ST_FAR)
			late_to_near(b);
	spin_unlock_irqrestore(&pp_lock, flags);
}

static bool pen_near(void)
{
	return READ_ONCE(seen_frame) &&
		time_before(jiffies, READ_ONCE(last_frame) + msecs_to_jiffies(range_ms));
}

/*
 * the buttons the display may report (bit 0 front, bit 1 back): not while a press belongs to the Bluetooth path,
 * and not after it until the display shows the button released (its frames come ~20 ms later: a pen that moved
 * into range during a press gave a page key plus a 17 ms stylus button, test 2026-11-20)
 */
unsigned int pipa_pen_display_buttons(unsigned int raw)
{
	unsigned long flags;
	unsigned int out = raw;
	int b;

	spin_lock_irqsave(&pp_lock, flags);
	for (b = 0; b < B_NUM; b++) {
		if (state[b] >= ST_FAR) {
			out &= ~BIT(b);
		} else if (tail[b]) {
			if (raw & BIT(b))
				out &= ~BIT(b);
			else
				tail[b] = false;
		}
	}
	spin_unlock_irqrestore(&pp_lock, flags);
	return out;
}

/* press and release of one key on the virtual device; pp_lock held */
static void vkey(unsigned int code)
{
	if (!vdev)
		return;
	input_report_key(vdev, code, 1);
	input_sync(vdev);
	input_report_key(vdev, code, 0);
	input_sync(vdev);
}

void pipa_vkey_super(void)
{
	unsigned long flags;

	spin_lock_irqsave(&pp_lock, flags);
	vkey(KEY_F18);
	spin_unlock_irqrestore(&pp_lock, flags);
}

static void long_fire(struct timer_list *t)
{
	int b = (t == &long_timer[B_FRONT]) ? B_FRONT : B_BACK;
	unsigned long flags;

	spin_lock_irqsave(&pp_lock, flags);
	if (state[b] == ST_FAR) {
		state[b] = ST_FAR_LONG;
		if (pend[b]) {   /* tap, then hold: the hold wins */
			del_timer(&dbl_timer[b]);
			pend[b] = false;
		}
		vkey(long_code[b]);
	}
	spin_unlock_irqrestore(&pp_lock, flags);
}

static void dbl_fire(struct timer_list *t)
{
	int b = (t == &dbl_timer[B_FRONT]) ? B_FRONT : B_BACK;
	unsigned long flags;

	spin_lock_irqsave(&pp_lock, flags);
	if (pend[b]) {
		pend[b] = false;
		vkey(custom_code[b]);
	}
	spin_unlock_irqrestore(&pp_lock, flags);
}

static bool pp_filter(struct input_handle *handle, unsigned int type, unsigned int code, int value)
{
	unsigned long flags;
	int b;

	if (type != EV_KEY)
		return false;
	if (code == bt_code[B_FRONT])
		b = B_FRONT;
	else if (code == bt_code[B_BACK])
		b = B_BACK;
	else
		return false;

	spin_lock_irqsave(&pp_lock, flags);
	if (value == 1 && state[b] == ST_IDLE) {
		bool near = pen_near();

		t_down[b] = jiffies;
		if (far_mode <= 0 || near) {
			state[b] = ST_NEAR;
			/* far_mode 0 with the pen away: no page key (the user turned the buttons off away from the screen) */
			near_hold(b, near && READ_ONCE(near_mode) == 1);
		} else {
			state[b] = ST_FAR;
			mod_timer(&long_timer[b], jiffies + msecs_to_jiffies(long_ms > 0 ? long_ms : 500));
		}
	} else if (value == 0) {
		bool quick = time_before(jiffies, t_down[b] + msecs_to_jiffies(long_ms > 0 ? long_ms : 500));
		bool was_page = near_release(b);

		if (state[b] == ST_NEAR && quick && !was_page)
			vkey(click_code[b]);
		if (state[b] >= ST_FAR)
			tail[b] = true;
		if (state[b] == ST_FAR) {
			del_timer(&long_timer[b]);
			if (far_mode == 3 && double_ms > 0) {
				if (pend[b]) {
					del_timer(&dbl_timer[b]);
					pend[b] = false;
					vkey(double_code[b]);
				} else {
					pend[b] = true;
					mod_timer(&dbl_timer[b], jiffies + msecs_to_jiffies(double_ms));
				}
			} else {
				vkey(far_mode == 3 ? custom_code[b] : far_mode == 2 ? stylus_code[b] : page_code[b]);
				if (far_mode == 2)
					vkey(click_code[b]);
			}
		}
		state[b] = ST_IDLE;
	}
	/* value 2 (autorepeat) and a second down: dropped */
	spin_unlock_irqrestore(&pp_lock, flags);
	return true;
}

static int pp_connect(struct input_handler *handler, struct input_dev *dev, const struct input_device_id *id)
{
	struct input_handle *handle;
	int err;

	if (!dev->name || !strstr(dev->name, "Smart Pen"))
		return -ENODEV;
	handle = kzalloc(sizeof(*handle), GFP_KERNEL);
	if (!handle)
		return -ENOMEM;
	handle->dev = dev;
	handle->handler = handler;
	handle->name = "pipa_pen_buttons";
	err = input_register_handle(handle);
	if (err)
		goto err_free;
	err = input_open_device(handle);
	if (err)
		goto err_unregister;
	pr_info("pipa_pen_buttons: owns the keys of %s\n", dev->name);
	return 0;

err_unregister:
	input_unregister_handle(handle);
err_free:
	kfree(handle);
	return err;
}

static void pp_disconnect(struct input_handle *handle)
{
	unsigned long flags;
	int b;

	input_close_device(handle);
	input_unregister_handle(handle);
	kfree(handle);
	spin_lock_irqsave(&pp_lock, flags);
	for (b = 0; b < B_NUM; b++) {
		del_timer(&long_timer[b]);
		del_timer(&dbl_timer[b]);
		pend[b] = false;
		tail[b] = false;
		state[b] = ST_IDLE;
		near_release(b);   /* hi15/hi16: never leave a stylus button or a page key held */
	}
	spin_unlock_irqrestore(&pp_lock, flags);
}

static const struct input_device_id pp_ids[] = {
	{
		.flags = INPUT_DEVICE_ID_MATCH_BUS | INPUT_DEVICE_ID_MATCH_EVBIT | INPUT_DEVICE_ID_MATCH_KEYBIT,
		.bustype = BUS_BLUETOOTH,
		.evbit = { BIT_MASK(EV_KEY) },
		.keybit = { [BIT_WORD(KEY_PAGEUP)] = BIT_MASK(KEY_PAGEUP) | BIT_MASK(KEY_PAGEDOWN) },
	},
	{ },
};

static struct input_handler pp_handler = {
	.filter = pp_filter,
	.connect = pp_connect,
	.disconnect = pp_disconnect,
	.name = "pipa_pen_buttons",
	.id_table = pp_ids,
};

static int __init pp_init(void)
{
	int b, err;

	vdev = input_allocate_device();
	if (!vdev)
		return -ENOMEM;
	vdev->name = "pipa_pen_buttons";
	vdev->phys = "pipa/pen";
	vdev->id.bustype = BUS_VIRTUAL;
	__set_bit(EV_KEY, vdev->evbit);
	__set_bit(KEY_F18, vdev->keybit);   /* keyboard Super key alone (BUGS 155) */
	for (b = 0; b < B_NUM; b++) {
		__set_bit(page_code[b], vdev->keybit);
		__set_bit(stylus_code[b], vdev->keybit);
		__set_bit(custom_code[b], vdev->keybit);
		__set_bit(double_code[b], vdev->keybit);
		__set_bit(long_code[b], vdev->keybit);
		__set_bit(click_code[b], vdev->keybit);
		timer_setup(&long_timer[b], long_fire, 0);
		timer_setup(&dbl_timer[b], dbl_fire, 0);
	}
	err = input_register_device(vdev);
	if (err) {
		input_free_device(vdev);
		vdev = NULL;
		return err;
	}
	err = input_register_handler(&pp_handler);
	if (err) {
		input_unregister_device(vdev);
		vdev = NULL;
	}
	return err;
}
late_initcall(pp_init);
