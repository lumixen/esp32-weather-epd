# Timezone names to POSIX TZ strings for esp32-weather-epd.
# Copyright (C) 2026  Igor Novgorodov
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.

"""Turn the configured timezone into the string the device's C library reads.

The C library on the device has no timezone database: it understands only POSIX
TZ strings such as ``CET-1CEST,M3.5.0,M10.5.0/3`` and silently uses UTC for
anything else, a name such as ``Europe/Zurich`` included. The rule in a POSIX
string covers both standard and daylight saving time, so the device changes
between them on its own.

Every zone file of the timezone database (TZif version 2 and later) ends with
the POSIX string for that zone, so a name is resolved by reading that line on
the build machine: from the system's database, or from the ``tzdata`` package
where the system has none (Windows).
"""

import importlib
import importlib.resources
import os
import re
import zoneinfo

EXAMPLE_NAME = "Europe/Zurich"
EXAMPLE_RULE = "CET-1CEST,M3.5.0,M10.5.0/3"

# Timezone database names: components of letters, digits, "_", "+" and "-",
# separated by "/". No "." is allowed, so a name cannot leave the database.
_NAME_RE = re.compile(r"[A-Za-z][A-Za-z0-9_+\-]*(?:/[A-Za-z0-9_+\-]+)*")

# POSIX TZ: std offset [dst [offset] [,start[/time],end[/time]]]
_ABBREVIATION = r"(?:[A-Za-z]{3,}|<[A-Za-z0-9+\-]{3,}>)"
_CLOCK = r"\d{1,3}(?::\d{1,2}(?::\d{1,2})?)?"
_OFFSET = rf"[+\-]?{_CLOCK}"
_DATE = r"(?:M\d{1,2}\.\d\.\d|J\d{1,3}|\d{1,3})"
_TRANSITION = rf"{_DATE}(?:/{_OFFSET})?"
# re.ASCII: without it \d also matches the digits of other scripts, which
# int() accepts and the device does not read.
_POSIX_RE = re.compile(
    rf"(?P<std>{_ABBREVIATION})(?P<std_offset>{_OFFSET})"
    rf"(?:(?P<dst>{_ABBREVIATION})(?P<dst_offset>{_OFFSET})?"
    rf"(?:,(?P<start>{_TRANSITION}),(?P<end>{_TRANSITION}))?)?",
    re.ASCII,
)

# Limits of a POSIX TZ string that the C library on the device (newlib,
# _tzset_unlocked_r()) reads as intended. It reports no error: on a field it
# rejects it silently falls back to UTC, and other fields it takes as they
# come, so the checks have to happen here.
_ABBREVIATION_MAX = 10  # newlib's TZNAME_MAX; a longer one drops the whole string
_OFFSET_HOURS_MAX = 24  # POSIX
# Zone files extend the changeover time from POSIX's 0..24 hours to -167..167
# (America/Nuuk has /-1, Asia/Jerusalem /26). The pinned toolchain's newlib
# reads both, but the sign only as of its release esp-4.3.0_20261030
# (espressif/newlib-esp32, tzset_r.c); earlier releases and the esp-4.6.0
# branch have no code for it. When a toolchain update loses it,
# test_c_library_reads_changeover_times_beyond_one_day fails: reject negative
# changeover times here then.
_CHANGEOVER_HOURS_MAX = 167


# Both lookups below compare every component of a name with the listing of its
# directory, not with the file system's idea of equality: a name must not
# validate on a case-insensitive disk and then fail on another machine.


def _system_file(name):
    """Path of the zone file in the system's timezone database, or None."""
    for root in zoneinfo.TZPATH:
        path = root
        try:
            for part in name.split("/"):
                if part not in os.listdir(path):
                    path = None
                    break
                path = os.path.join(path, part)
        except OSError:
            continue
        if path is not None and os.path.isfile(path):
            return path
    return None


def _package_zone(name):
    """Contents of the zone file in the ``tzdata`` package, or None."""
    try:
        entry = importlib.resources.files("tzdata.zoneinfo")
    except ModuleNotFoundError:
        return None
    try:
        for part in name.split("/"):
            if part not in [child.name for child in entry.iterdir()]:
                return None
            entry = entry / part
        return entry.read_bytes() if entry.is_file() else None
    except OSError:
        return None


def _read_zone(name):
    """Contents of the zone file for a database name, or None if unknown."""
    path = _system_file(name)
    if path is not None:
        with open(path, "rb") as handle:
            zone = handle.read()
    else:
        zone = _package_zone(name)
    # The database directories also hold tables that are not zones.
    return zone if zone is not None and zone.startswith(b"TZif") else None


def _rule_of(zone):
    """The POSIX TZ string at the end of a zone file, or None if it has none."""
    if zone[4:5] < b"2" or not zone.endswith(b"\n"):
        return None  # version 1, which has no such line
    start = zone.rfind(b"\n", 0, len(zone) - 1)
    if start < 0:
        return None
    return zone[start + 1 : -1].decode("ascii", "replace")


def database_available():
    """Whether timezone names can be resolved on this machine."""
    return _read_zone("UTC") is not None


def is_posix_string(value):
    """Whether the value has the form of a POSIX TZ string (see rule_problem())."""
    return _POSIX_RE.fullmatch(value) is not None


def _clock_problem(clock, hours_max, what):
    """Why hh[:mm[:ss]] is out of range, or None."""
    fields = [int(field) for field in clock.split(":")]
    limits = ((hours_max, "hours"), (59, "minutes"), (59, "seconds"))
    for field, (limit, unit) in zip(fields, limits):
        if field > limit:
            return f"{what} {clock} has {field} {unit} (at most {limit})"
    return None


def _date_problem(date):
    """Why a changeover date is out of range, or None."""
    if date.startswith("M"):
        month, week, day = (int(field) for field in date[1:].split("."))
        if not 1 <= month <= 12:
            return f"{date} has month {month} (1 to 12)"
        if not 1 <= week <= 5:
            return f"{date} has week {week} (1 to 5)"
        if day > 6:
            return f"{date} has weekday {day} (0 to 6)"
    elif date.startswith("J"):
        if not 1 <= int(date[1:]) <= 365:
            return f"{date} has day {int(date[1:])} (1 to 365)"
    elif int(date) > 365:
        return f"day {date} is past 365"
    return None


def rule_problem(rule):
    """Why the device would not read a POSIX TZ string as intended, or None.

    The string must have the form is_posix_string() accepts.
    """
    parts = _POSIX_RE.fullmatch(rule)
    for abbreviation in (parts["std"], parts["dst"]):
        if abbreviation and len(abbreviation.strip("<>")) > _ABBREVIATION_MAX:
            return f"the abbreviation {abbreviation} is longer than {_ABBREVIATION_MAX} characters"
    for offset in (parts["std_offset"], parts["dst_offset"]):
        problem = offset and _clock_problem(offset.lstrip("+-"), _OFFSET_HOURS_MAX, "the UTC offset")
        if problem:
            return problem
    for changeover in (parts["start"], parts["end"]):
        if not changeover:
            continue
        date, _, clock = changeover.partition("/")
        problem = _date_problem(date)
        if problem:
            return f"the changeover date {problem}"
        problem = clock and _clock_problem(clock.lstrip("+-"), _CHANGEOVER_HOURS_MAX, "the changeover time")
        if problem:
            return problem
    return None


def resolve(value):
    """Return the POSIX TZ string for a timezone name or a POSIX TZ string.

    Raises ValueError with a message for the user when the value is neither,
    or when the device would not read the string as intended.
    """
    looks_like_name = _NAME_RE.fullmatch(value) is not None
    if looks_like_name:
        zone = _read_zone(value)
        if zone is not None:
            rule = _rule_of(zone)
            if rule and is_posix_string(rule):
                problem = rule_problem(rule)
                if problem is None:
                    return rule
                raise ValueError(
                    f"the timezone database has the rule {rule} for '{value}', which the device "
                    f"cannot use: {problem}. Write a POSIX TZ string instead, for example {EXAMPLE_RULE}"
                )
            if not is_posix_string(value):
                raise ValueError(
                    f"the timezone database on this machine has no usable rule for '{value}'; "
                    f"write the POSIX TZ string instead, for example {EXAMPLE_RULE}"
                )
    if is_posix_string(value):
        problem = rule_problem(value)
        if problem is not None:
            raise ValueError(f"the POSIX TZ string '{value}' cannot be used: {problem}")
        return value
    if looks_like_name and not database_available():
        raise ValueError(
            f"cannot look up the timezone '{value}': this machine has no timezone database. "
            f"Install it with 'pip install tzdata', or write the POSIX TZ string instead, "
            f"for example {EXAMPLE_RULE}"
        )
    raise ValueError(
        f"unknown timezone '{value}': use a timezone database name such as {EXAMPLE_NAME} "
        f"(names are case-sensitive) or a POSIX TZ string such as {EXAMPLE_RULE}"
    )
