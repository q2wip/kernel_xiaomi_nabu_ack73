/* SPDX-License-Identifier: GPL-2.0+ */
/* Xiaomi Pad 5 batterysecret ABI. All protocol state is serialized by port->lock. */
#define NABU_SVID	0x2717
#define NABU_REQUEST	((NABU_SVID << 16) | 0x100)
#define NABU_ACK	((NABU_SVID << 16) | 0x200)

enum nabu_cmd {
	NABU_DISCONNECTED,
	NABU_VERSION,
	NABU_VOLTAGE,
	NABU_TEMP,
	NABU_SEED,
	NABU_AUTH,
	NABU_VERIFIED,
	NABU_COMPENSATION,
	NABU_CONNECTED,
	NABU_FAILED,
};

static bool nabu_daemon(void)
{
	struct lsm_context ctx = {};
	struct lsm_prop prop;
	bool ok;

	if (!uid_eq(current_euid(), GLOBAL_ROOT_UID))
		return false;
	security_current_getlsmprop_subj(&prop);
	if (security_lsmprop_to_secctx(&prop, &ctx, LSM_ID_SELINUX) < 0)
		return false;
	ok = ctx.context && !strcmp(ctx.context, "u:r:vendor_batterysecret:s0");
	security_release_secctx(&ctx);
	return ok;
}

static bool nabu_sink(struct tcpm_port *port)
{
	return port->registered && port->attached && port->explicit_contract &&
	       port->pwr_role == TYPEC_SINK && port->vbus_charge;
}

static void nabu_clear(struct tcpm_port *port)
{
	struct nabu_auth *a = port->nabu;

	a->seeded = false;
	a->response_read = false;
	a->refresh_caps = false;
	a->pd_ok = false;
	a->usb_ok = false;
	a->expires = 0;
	memzero_explicit(a->data, sizeof(a->data));
	if (a->verified) {
		WRITE_ONCE(a->verified, false);
		power_supply_changed(port->psy);
	}
}

static void nabu_disconnect(struct tcpm_port *port)
{
	struct nabu_auth *a = port->nabu;

	if (!a)
		return;
	nabu_clear(port);
	a->adapter = 0;
	a->verifying = false;
	a->reply = NABU_DISCONNECTED;
	if (a->pending) {
		a->pending = 0;
		port->vdm_state = VDM_STATE_DONE;
		port->vdm_sm_running = false;
		if (port->ams == UNSTRUCTURED_VDMS)
			tcpm_ams_finish(port);
	}
	if (a->connected) {
		a->connected = false;
		if (a->usb)
			power_supply_changed(a->usb);
	}
}

static void nabu_discovered(struct tcpm_port *port)
{
	struct nabu_auth *a = port->nabu;
	int i;

	if (!a || !a->usb || a->connected || !a->adapter || !nabu_sink(port) ||
	    port->state != SNK_READY || port->vdm_sm_running)
		return;
	for (i = 0; i < port->mode_data.nsvids; i++) {
		if (port->mode_data.svids[i] == NABU_SVID) {
			a->connected = true;
			a->reply = NABU_CONNECTED;
			complete(&a->discovered);
			power_supply_changed(a->usb);
			return;
		}
	}
}

static void nabu_request_failed(struct tcpm_port *port)
{
	struct nabu_auth *a = port->nabu;

	if (a->pending == NABU_SEED || a->pending == NABU_AUTH)
		nabu_clear(port);
	a->pending = 0;
	dev_warn_ratelimited(port->dev, "Nabu adapter transaction failed\n");
	a->reply = NABU_FAILED;
}

/* batterysecret can report success while its final VDM is still in flight. */
static void nabu_refresh_caps(struct tcpm_port *port)
{
	struct nabu_auth *a = port->nabu;

	if (!a || !a->refresh_caps || !a->verified || !nabu_sink(port) ||
	    port->pps_data.active || port->state != SNK_READY ||
	    port->ams != NONE_AMS || port->vdm_sm_running)
		return;
	a->refresh_caps = false;
	port->upcoming_state = SNK_REFRESH_SOURCE_CAPS;
	tcpm_ams_start(port, GET_SOURCE_CAPABILITIES);
}

static bool nabu_receive(struct tcpm_port *port, const u32 *p, int cnt,
			 enum tcpm_transmit_type sop)
{
	struct nabu_auth *a = port->nabu;
	u8 cmd;

	if (!a || !a->connected || !cnt || PD_VDO_SVDM(p[0]) ||
	    PD_VDO_VID(p[0]) != NABU_SVID)
		return false;
	cmd = a->pending;
	if (!cmd || sop != TCPC_TX_SOP || port->vdm_state != VDM_STATE_BUSY ||
	    port->ams != UNSTRUCTURED_VDMS || !nabu_sink(port) || !a->connected ||
	    p[0] != (NABU_ACK | cmd))
		return true;

	port->vdm_state = VDM_STATE_DONE;
	port->vdm_sm_running = false;
	tcpm_ams_finish(port);
	/*
	 * The d561 returns one VDO with its seed ACK. Only the subsequent
	 * full authentication response can be presented for verification.
	 */
	if ((cmd <= NABU_TEMP && cnt != 2) ||
	    (cmd == NABU_SEED && cnt != 1 && cnt != 5 &&
	     !(a->adapter == 0xd561 && cnt == 2)) ||
	    (cmd == NABU_AUTH && cnt != 5) ||
	    (cmd >= NABU_VERIFIED && cnt != 1 && cnt != 2) ||
	    ((cmd == NABU_SEED || cmd == NABU_AUTH) &&
	     time_after_eq(jiffies, a->expires))) {
		dev_warn_ratelimited(port->dev, "Nabu adapter rejected reply %u, objects %d\n",
				     cmd, cnt);
		nabu_request_failed(port);
		return true;
	}

	a->pending = 0;
	dev_info_ratelimited(port->dev, "Nabu adapter reply %u\n", cmd);
	a->reply = cmd;
	if (cmd == NABU_SEED)
		a->seeded = true;
	else if (cmd == NABU_AUTH)
		memcpy(a->data, p + 1, sizeof(a->data));
	else if (cmd <= NABU_TEMP)
		a->data[0] = p[1];
	nabu_refresh_caps(port);
	return true;
}

static int nabu_parse(const char *buf, size_t len, u32 *words)
{
	u8 bytes[16];
	int cmd, i;

	if (len && (buf[len - 1] == '\n' || !buf[len - 1]))
		len--;
	if (len < 3 || buf[1] != ',' || buf[0] < '1' || buf[0] > '7')
		return -EINVAL;
	cmd = buf[0] - '0';
	len -= 2;
	buf += 2;
	if (cmd <= NABU_TEMP)
		return len == 4 && !strncasecmp(buf, "null", 4) ? cmd : -EINVAL;
	if (len != (cmd <= NABU_AUTH ? 32 : 8) || hex2bin(bytes, buf, len / 2))
		return -EINVAL;
	if (cmd <= NABU_AUTH) {
		for (i = 0; i < 4; i++)
			words[i] = get_unaligned_be32(bytes + 4 * i);
	} else {
		words[0] = get_unaligned_le32(bytes);
	}
	memzero_explicit(bytes, sizeof(bytes));
	return cmd;
}

static ssize_t request_vdm_cmd_store(struct device *dev, struct device_attribute *attr,
				     const char *buf, size_t len)
{
	struct tcpm_port *port = dev_get_drvdata(dev);
	struct nabu_auth *a = port->nabu;
	u32 words[4] = {};
	int cmd, count;

	if (!nabu_daemon())
		return -EACCES;
	cmd = nabu_parse(buf, len, words);
	if (cmd < 0) {
		dev_warn_ratelimited(port->dev, "Nabu adapter invalid command length %zu\n", len);
		return cmd;
	}

	guard(mutex)(&port->lock);
	if (!nabu_sink(port) || !a->connected)
		return -ENOTCONN;
	if (port->state != SNK_READY || port->ams != NONE_AMS || a->pending ||
	    port->vdm_sm_running || port->vdm_state > VDM_STATE_DONE)
		return -EBUSY;

	if (cmd == NABU_SEED) {
		nabu_clear(port);
		a->expires = jiffies + msecs_to_jiffies(10000);
	} else if (cmd == NABU_AUTH) {
		if (!a->seeded || time_after_eq(jiffies, a->expires))
			return -EPROTO;
		a->seeded = false;
	} else if (cmd >= NABU_VERIFIED && !a->verified && !a->response_read) {
		return -EPROTO;
	}

	count = cmd <= NABU_TEMP ? 0 : cmd <= NABU_AUTH ? 4 : 1;
	dev_info_ratelimited(port->dev, "Nabu adapter request %d\n", cmd);
	a->pending = cmd;
	a->reply = NABU_CONNECTED;
	tcpm_queue_vdm(port, NABU_REQUEST | cmd, words, count, TCPC_TX_SOP);
	memzero_explicit(words, sizeof(words));
	return len;
}

/* Retain the 4.14 byte strings without a trailing newline for the vendor parser. */
static ssize_t request_vdm_cmd_show(struct device *dev, struct device_attribute *attr,
				    char *buf)
{
	struct tcpm_port *port = dev_get_drvdata(dev);
	struct nabu_auth *a = port->nabu;

	if (!nabu_daemon())
		return -EACCES;
	guard(mutex)(&port->lock);
	switch (a->reply) {
	case NABU_VERSION:
		return sysfs_emit(buf, "%d,%x", a->reply, a->data[0]);
	case NABU_TEMP:
	case NABU_VOLTAGE:
		return sysfs_emit(buf, "%d,%u", a->reply, (a->data[0] & 0xffff) *
				  (a->reply == NABU_TEMP ? 10 : 10000));
	case NABU_AUTH:
		if (!a->connected || time_after_eq(jiffies, a->expires))
			return -ETIMEDOUT;
		a->response_read = true;
		return sysfs_emit(buf, "%d,%08x%08x%08x%08x", a->reply, a->data[0],
				  a->data[1], a->data[2], a->data[3]);
	default:
		return sysfs_emit(buf, "%d,Null", a->reply);
	}
}
static DEVICE_ATTR_ADMIN_RW(request_vdm_cmd);

static ssize_t nabu_result(struct tcpm_port *port, const char *buf, size_t len, bool usb)
{
	struct nabu_auth *a = port->nabu;
	size_t n;
	bool pass;

	if (!nabu_daemon())
		return -EACCES;
	/*
	 * The vendor service writes a fixed buffer (70 bytes on USB).
	 * Like the original power_supply ABI, parse only the terminated
	 * decimal string. Require exactly one binary digit, optionally LF.
	 */
	if (!len || len > 70)
		return -EINVAL;
	n = strnlen(buf, len);
	if (n == 2 && buf[1] == '\n')
		n--;
	if (n != 1 || (buf[0] != '0' && buf[0] != '1') || kstrtobool(buf, &pass))
		return -EINVAL;

	guard(mutex)(&port->lock);
	dev_info_ratelimited(port->dev, "Nabu adapter %s verdict: %d\n",
			     usb ? "USB" : "PD", pass);
	if (!pass) {
		nabu_clear(port);
		a->reply = a->connected ? NABU_CONNECTED : NABU_DISCONNECTED;
		return len;
	}
	if (!nabu_sink(port) || !a->connected || !a->response_read ||
	    time_after_eq(jiffies, a->expires))
		return -EPROTO;
	if (usb)
		a->usb_ok = true;
	else
		a->pd_ok = true;
	if (!a->verified && a->usb_ok && a->pd_ok) {
		WRITE_ONCE(a->verified, true);
		power_supply_changed(port->psy);
		dev_info(port->dev, "Nabu adapter verified by batterysecret\n");
		a->refresh_caps = true;
		nabu_refresh_caps(port);
	}
	return len;
}

static bool nabu_vote(struct tcpm_port *port, bool vote)
{
	struct nabu_auth *a = port->nabu;

	if (a->verified)
		return true;
	return vote && a->response_read && nabu_sink(port) && a->connected &&
	       !time_after_eq(jiffies, a->expires) && nabu_daemon();
}

static ssize_t usbpd_verifed_store(struct device *dev, struct device_attribute *attr,
				   const char *buf, size_t len)
{
	return nabu_result(dev_get_drvdata(dev), buf, len, false);
}

static ssize_t usbpd_verifed_show(struct device *dev, struct device_attribute *attr,
				  char *buf)
{
	struct tcpm_port *port = dev_get_drvdata(dev);

	/* Let the service read back its own vote before the second write. */
	guard(mutex)(&port->lock);
	return sysfs_emit(buf, "%d\n", nabu_vote(port, port->nabu->pd_ok));
}
static DEVICE_ATTR_ADMIN_RW(usbpd_verifed);

static ssize_t verify_process_store(struct device *dev, struct device_attribute *attr,
				    const char *buf, size_t len)
{
	struct tcpm_port *port = dev_get_drvdata(dev);
	bool value;

	if (!nabu_daemon())
		return -EACCES;
	if (kstrtobool(buf, &value))
		return -EINVAL;
	guard(mutex)(&port->lock);
	port->nabu->verifying = value && port->nabu->connected;
	return len;
}

static ssize_t verify_process_show(struct device *dev, struct device_attribute *attr,
				   char *buf)
{
	struct tcpm_port *port = dev_get_drvdata(dev);

	guard(mutex)(&port->lock);
	return sysfs_emit(buf, "%d\n", port->nabu->verifying);
}
static DEVICE_ATTR_ADMIN_RW(verify_process);

static ssize_t current_pr_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct tcpm_port *port = dev_get_drvdata(dev);

	guard(mutex)(&port->lock);
	return sysfs_emit(buf, "%s", port->pwr_role == TYPEC_SINK ? "sink" : "source");
}
static DEVICE_ATTR_RO(current_pr);

static ssize_t current_state_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct tcpm_port *port = dev_get_drvdata(dev);

	guard(mutex)(&port->lock);
	return sysfs_emit(buf, "%s", nabu_sink(port) && port->state == SNK_READY ?
			  "SNK_Ready" : "Not_Ready");
}
static DEVICE_ATTR_RO(current_state);

static ssize_t adapter_id_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct tcpm_port *port = dev_get_drvdata(dev);

	guard(mutex)(&port->lock);
	return sysfs_emit(buf, "%08x", port->nabu->connected ? port->nabu->adapter : 0);
}
static DEVICE_ATTR_RO(adapter_id);

static ssize_t adapter_svid_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct tcpm_port *port = dev_get_drvdata(dev);

	guard(mutex)(&port->lock);
	return sysfs_emit(buf, "%04x", port->nabu->connected ? NABU_SVID : 0);
}
static DEVICE_ATTR_RO(adapter_svid);

static ssize_t pdo2_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct tcpm_port *port = dev_get_drvdata(dev);

	guard(mutex)(&port->lock);
	return sysfs_emit(buf, "%08x", nabu_sink(port) && port->nr_source_caps > 1 ?
			  port->source_caps[1] : 0);
}
static DEVICE_ATTR_RO(pdo2);

static ssize_t data_role_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct tcpm_port *port = dev_get_drvdata(dev);

	guard(mutex)(&port->lock);
	return sysfs_emit(buf, "%s", port->data_role == TYPEC_HOST ? "host" : "device");
}

/* Called under both TCPM locks. Never enter the non-PD reset fallback. */
static int nabu_dr_check(struct tcpm_port *port)
{
	struct nabu_auth *a = port->nabu;

	if (!a || !a->connected || !a->adapter || !nabu_sink(port) ||
	    !port->pd_capable || port->vbus_source || !port->nr_source_caps ||
	    !(port->source_caps[0] & PDO_FIXED_DATA_SWAP))
		return -ENOTCONN;
	if (port->state != SNK_READY || port->pps_data.active ||
	    port->ams != NONE_AMS || port->swap_pending || a->pending ||
	    port->vdm_sm_running || port->vdm_state > VDM_STATE_DONE)
		return -EBUSY;
	return 0;
}

static ssize_t data_role_store(struct device *dev, struct device_attribute *attr,
			       const char *buf, size_t len)
{
	struct tcpm_port *port = dev_get_drvdata(dev);
	int ret;

	if (!nabu_daemon())
		return -EACCES;
	/* The vendor service requests DFP while continuing to draw power. */
	if ((len != 4 && (len != 5 || (buf[4] && buf[4] != '\n'))) ||
	    memcmp(buf, "host", 4))
		return -EINVAL;
	ret = tcpm_dr_set_role(port, TYPEC_HOST, true);
	dev_info_ratelimited(port->dev, "Nabu adapter data role request: %d\n", ret);
	return ret ? ret : len;
}
static DEVICE_ATTR_RW(data_role);

static ssize_t real_type_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct tcpm_port *port = power_supply_get_drvdata(dev_get_drvdata(dev));

	guard(mutex)(&port->lock);
	return sysfs_emit(buf, "%s\n", nabu_sink(port) ? "USB_PD" : "Unknown");
}
static DEVICE_ATTR_RO(real_type);

static ssize_t pd_authentication_store(struct device *dev, struct device_attribute *attr,
				       const char *buf, size_t len)
{
	return nabu_result(power_supply_get_drvdata(dev_get_drvdata(dev)), buf, len, true);
}

static ssize_t pd_authentication_show(struct device *dev, struct device_attribute *attr,
				      char *buf)
{
	struct tcpm_port *port = power_supply_get_drvdata(dev_get_drvdata(dev));

	/* Let the service read back its own vote before the second write. */
	guard(mutex)(&port->lock);
	return sysfs_emit(buf, "%d\n", nabu_vote(port, port->nabu->usb_ok));
}
static DEVICE_ATTR_ADMIN_RW(pd_authentication);

static struct attribute *nabu_pd_attrs[] = {
	&dev_attr_current_pr.attr,
	&dev_attr_current_state.attr,
	&dev_attr_pdo2.attr,
	&dev_attr_adapter_svid.attr,
	&dev_attr_adapter_id.attr,
	&dev_attr_usbpd_verifed.attr,
	&dev_attr_verify_process.attr,
	&dev_attr_request_vdm_cmd.attr,
	NULL
};
ATTRIBUTE_GROUPS(nabu_pd);

static struct attribute *nabu_role_attrs[] = { &dev_attr_data_role.attr, NULL };
ATTRIBUTE_GROUPS(nabu_role);

static struct attribute *nabu_usb_attrs[] = {
	&dev_attr_real_type.attr,
	&dev_attr_pd_authentication.attr,
	NULL
};
ATTRIBUTE_GROUPS(nabu_usb);

static int nabu_online(struct power_supply *psy, enum power_supply_property prop,
		       union power_supply_propval *val)
{
	struct tcpm_port *port = power_supply_get_drvdata(psy);

	if (prop != POWER_SUPPLY_PROP_ONLINE)
		return -EINVAL;
	val->intval = READ_ONCE(port->vbus_charge);
	return 0;
}

static const enum power_supply_property nabu_props[] = { POWER_SUPPLY_PROP_ONLINE };
static const struct power_supply_desc nabu_supply = {
	.name = "usb",
	.type = POWER_SUPPLY_TYPE_USB,
	.properties = nabu_props,
	.num_properties = ARRAY_SIZE(nabu_props),
	.get_property = nabu_online,
};
static const struct class nabu_pd_class = { .name = "usbpd" };
static const struct class nabu_role_class = { .name = "dual_role_usb" };

static int nabu_register(struct tcpm_port *port)
{
	struct power_supply_config cfg = { .drv_data = port, .attr_grp = nabu_usb_groups };
	struct nabu_auth *a = port->nabu;
	struct power_supply *usb;
	int ret;

	init_completion(&a->discovered);
	ret = class_register(&nabu_pd_class);
	if (ret)
		return ret;
	ret = class_register(&nabu_role_class);
	if (ret)
		goto unregister_pd;
	a->pd = device_create_with_groups(&nabu_pd_class, port->dev, 0, port,
					  nabu_pd_groups, "usbpd0");
	if (IS_ERR(a->pd)) {
		ret = PTR_ERR(a->pd);
		goto unregister_role;
	}
	a->role = device_create_with_groups(&nabu_role_class, a->pd, 0, port,
					    nabu_role_groups, "otg_default");
	if (IS_ERR(a->role)) {
		ret = PTR_ERR(a->role);
		goto remove_pd;
	}
	/* This event source has no fwnode. Charger drivers still bind to TCPM. */
	usb = power_supply_register(a->pd, &nabu_supply, &cfg);
	if (!IS_ERR(usb)) {
		a->usb = usb;
		return 0;
	}
	ret = PTR_ERR(usb);
	device_unregister(a->role);
remove_pd:
	device_unregister(a->pd);
unregister_role:
	class_unregister(&nabu_role_class);
unregister_pd:
	class_unregister(&nabu_pd_class);
	return ret;
}

static void nabu_unregister(struct tcpm_port *port)
{
	struct nabu_auth *a = port->nabu;
	struct power_supply *usb;

	if (!a || !a->usb)
		return;
	scoped_guard(mutex, &port->lock) {
		usb = a->usb;
		a->usb = NULL;
		nabu_disconnect(port);
	}
	power_supply_unregister(usb);
	device_unregister(a->role);
	device_unregister(a->pd);
	class_unregister(&nabu_role_class);
	class_unregister(&nabu_pd_class);
}
