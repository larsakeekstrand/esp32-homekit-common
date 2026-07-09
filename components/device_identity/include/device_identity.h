//
// device_identity.h — unique per-device identity derived from the eFuse MAC.
// All strings are computed once, on first call, and remain valid forever.
//
// Contract: the first call must complete before concurrent callers exist
// (lazy init is not thread-safe). Call any getter once early in app_main —
// e.g. a boot self-check log line — before starting other tasks.
//
#pragma once

/* "<Prefix>-XXXX" where XXXX = last two STA-MAC bytes in uppercase hex,
 * e.g. "Cam-132C". Prefix from CONFIG_DEVICE_IDENTITY_PREFIX. */
const char *device_identity_name(void);

/* Lowercase variant of device_identity_name(), e.g. "cam-132c". */
const char *device_identity_hostname(void);

/* Full STA MAC as 12 uppercase hex chars, e.g. "F008D1C9132C". */
const char *device_identity_serial(void);
