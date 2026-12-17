"""Summarize a privately supplied recorder log without printing paths or identifiers."""
import argparse
import json
import math
import re
import statistics
from pathlib import Path

MAX_BYTES = 32 * 1024 * 1024
MAX_LINE = 8192


def number(value, maximum=1e15):
    return type(value) in (int, float) and 0 <= value <= maximum and math.isfinite(value)


def frame_count(value):
    # The native recorder writes whole frame counts with a decimal suffix.
    return number(value, 16384) and value == int(value)


def distribution(values):
    if not values:
        return {"count": 0, "minimum": None, "median": None, "maximum": None}
    return {"count": len(values), "minimum": min(values),
            "median": statistics.median(values), "maximum": max(values)}


def race_cpu_windows(samples, origin, sample_positions):
    if origin is None:
        return distribution([])
    ranges = []
    previous = None
    settings_keys = ("render_width", "render_height", "frame_limit", "hd_timing_requested",
                     "transform_trial_requested", "transform_trial_generation")
    rounding_ns = 150_000  # Sample elapsed time and duration are rounded to 0.1 ms.
    for row in samples:
        end = origin + round(row["elapsed_s"] * 1e9)
        begin = end - round(row["interval_s"] * 1e9)
        adjacent = previous is not None and sample_positions[id(row)] == sample_positions[id(previous)] + 1
        if adjacent and abs(begin - ranges[-1][1]) <= rounding_ns and all(
                row.get(key) == previous.get(key) for key in settings_keys):
            ranges[-1] = (ranges[-1][0], end)
        else:
            ranges.append((begin, end))
        previous = row

    seen = set()
    values = []
    for row in samples:
        identity = row["game_cpu_sample_id"]
        start, end = row.get("game_cpu_sample_start_ns"), row.get("game_cpu_sample_end_ns")
        value = row.get("game_cpu_ms_per_frame")
        row_end = origin + round(row["elapsed_s"] * 1e9)
        if not identity or identity in seen or start is None or end > row_end + rounding_ns or not number(value):
            continue
        if any(left + rounding_ns <= start < end <= right - rounding_ns for left, right in ranges):
            seen.add(identity)
            values.append(value)
    return distribution(values)


def render_conditions(samples):
    return {
        "render_sizes": sorted({(r["render_width"], r["render_height"]) for r in samples
                              if all(type(r.get(k)) is int and 0 < r[k] <= 16384
                                     for k in ("render_width", "render_height"))}),
        "frame_limits": sorted({r["frame_limit"] for r in samples
                                if type(r.get("frame_limit")) is int}),
        "timing_art_modes": [label for mode, label in
                             ((False, "original"), (True, "hd_requested"), (None, "unavailable"))
                             if any(r.get("hd_timing_requested") is mode for r in samples)],
        "transform_trial_modes": sorted({r.get("transform_trial_requested", "legacy_unlabelled") for r in samples}),
        "complete_render_conditions": all(
            type(r.get("frame_limit")) is int
            and all(type(r.get(k)) is int and 0 < r[k] <= 16384
                    for k in ("render_width", "render_height")) for r in samples),
    }


def main_wait_metrics(rows):
    # Whole calls only; elapsed includes nested dispatch/render work, not idle.
    calls = elapsed = seconds = 0
    reasons = {key: 0 for key in ("finished", "stopped", "timed_out", "handled_source", "other")}
    maxima = []
    for row in rows:
        duration = row.get("interval_s")
        count = row.get("main_wait_calls")
        total = row.get("main_wait_elapsed_ms")
        longest = row.get("main_wait_max_ms")
        values = {key: row.get("main_wait_" + key) for key in reasons}
        if not (number(duration, 2.5) and duration > 0
                and number(count, 10000000) and count == int(count)
                and all(number(value, count) and value == int(value) for value in values.values())
                and sum(values.values()) == count
                and number(total, duration * 1000 + 0.1) and number(longest, total)
                and (count > 0 or total == longest == 0)):
            continue
        calls += count
        elapsed += total
        seconds += duration
        maxima.append(longest)
        for key, value in values.items():
            reasons[key] += value
    return {
        "main_wait_measured_seconds": seconds,
        "main_wait_calls_per_second": calls / seconds if seconds else None,
        "main_wait_elapsed_ms_per_call": elapsed / calls if calls else None,
        "main_wait_max_ms": max(maxima, default=None),
        **{"main_wait_" + key + "_fraction": value / calls if calls else None
           for key, value in reasons.items()},
    }


def stable_interval_metrics(rows):
    slow = total = 0
    unlocked_swaps = unlocked_slow = 0
    deadline_swaps = deadline_misses = 0
    pacing_samples = slow_samples = 0
    hitch_samples = hitch_observations = 0
    previous_slow_end = None
    slow_run = longest_slow_run = 0.0
    pump_count = pump_seconds = 0
    swap_calls = 0
    swap_host_ms = 0
    swap_host_maxima = []
    queue = []
    execution = []
    execution_maxima = []
    queue_maxima = []
    display_rates = []
    display_targets = []
    callback_total = late_callback_total = 0
    measured_targets = slow_targets = 0
    callback_max_late_ms = []
    for row in rows:
        swaps = row.get("swap_intervals_count")
        late = row.get("swap_intervals_over_20ms")
        if number(swaps) and number(late, swaps):
            total += swaps
            slow += late
        late_unlocked = row.get("swap_intervals_over_18ms")
        if (type(row.get("frame_limit")) is int and row["frame_limit"] == 0
                and number(swaps) and number(late_unlocked, swaps)):
            unlocked_swaps += swaps
            unlocked_slow += late_unlocked
        missed_deadline = row.get("swap_intervals_over_60fps_budget")
        if (type(row.get("frame_limit")) is int and row["frame_limit"] == 0
                and number(swaps) and number(missed_deadline, swaps)):
            deadline_swaps += swaps
            deadline_misses += missed_deadline
        interval = row.get("interval_s")
        elapsed = row.get("elapsed_s")
        pumps = row.get("foreground_event_pumps_interval")
        if (number(pumps) and pumps == int(pumps)
                and number(interval, 2.5) and interval > 0):
            pump_count += pumps
            pump_seconds += interval
        if (type(row.get("frame_limit")) is int and row["frame_limit"] == 0
                and number(swaps) and swaps > 0 and number(late_unlocked, swaps)
                and number(interval, 2.5) and interval > 0 and number(elapsed, 3600)):
            pacing_samples += 1
            if late_unlocked * 2 >= swaps:
                slow_samples += 1
                # Each of the three time values is rounded to four decimal places.
                contiguous = (previous_slow_end is not None
                              and abs(elapsed - interval - previous_slow_end) <= 0.0002)
                slow_run = slow_run + interval if contiguous else interval
                longest_slow_run = max(longest_slow_run, slow_run)
                previous_slow_end = elapsed
            else:
                previous_slow_end = None
                longest_swap = row.get("swap_interval_max_ms")
                if number(longest_swap) and longest_swap > 0:
                    hitch_observations += 1
                    if longest_swap >= 50:
                        hitch_samples += 1
        else:
            previous_slow_end = None
        measured_calls = row.get("swap_calls_count")
        host_total = row.get("swap_call_total_ms")
        host_max = row.get("swap_call_max_ms")
        if (number(swaps) and number(measured_calls, swaps) and measured_calls >= 1
                and number(host_total) and number(host_max, host_total)):
            swap_calls += measured_calls
            swap_host_ms += host_total
            swap_host_maxima.append(host_max)
        callbacks = row.get("display_link_callbacks")
        target = row.get("display_link_mean_target_ms")
        if number(callbacks, 10000) and number(interval, 2.5) and interval > 0:
            display_rates.append(callbacks / interval)
            if callbacks and number(target, 1000) and target > 0:
                display_targets.append(target)
            slow_display_targets = row.get("display_link_targets_over_20ms")
            if (callbacks and callbacks == int(callbacks) and number(slow_display_targets, callbacks)
                    and slow_display_targets == int(slow_display_targets)):
                measured_targets += callbacks
                slow_targets += slow_display_targets
            late_callbacks = row.get("display_link_late_callbacks")
            max_late = row.get("display_link_max_late_ms")
            if callbacks and number(late_callbacks, callbacks) and number(max_late):
                callback_total += callbacks
                late_callback_total += late_callbacks
                callback_max_late_ms.append(max_late)
        calls = row.get("renderer_calls_interval")
        if number(calls) and calls >= 1:
            for key, values in (("renderer_queue_ms_interval", queue),
                                ("renderer_execution_ms_interval", execution)):
                elapsed = row.get(key)
                if number(elapsed):
                    values.append(elapsed / calls)
            total_execution = row.get("renderer_execution_ms_interval")
            max_execution = row.get("renderer_execution_max_ms")
            if number(total_execution) and number(max_execution, total_execution):
                execution_maxima.append(max_execution)
            total_queue = row.get("renderer_queue_ms_interval")
            max_queue = row.get("renderer_queue_max_ms")
            if number(total_queue) and number(max_queue, total_queue):
                queue_maxima.append(max_queue)
    return {
        "sample_intervals": len(rows),
        **main_wait_metrics(rows),
        "foreground_event_pump_samples_seconds": pump_seconds,
        "foreground_event_pumps_per_second": pump_count / pump_seconds if pump_seconds else None,
        "observed_swap_intervals": total,
        "swap_fraction_over_20ms": slow / total if total else None,
        "unlocked_observed_swap_intervals": unlocked_swaps,
        "unlocked_swap_fraction_over_18ms": unlocked_slow / unlocked_swaps if unlocked_swaps else None,
        "unlocked_60fps_budget_swap_intervals": deadline_swaps,
        "unlocked_swap_fraction_over_60fps_budget": deadline_misses / deadline_swaps if deadline_swaps else None,
        "unlocked_pacing_samples": pacing_samples,
        "unlocked_majority_slow_sample_fraction": slow_samples / pacing_samples if pacing_samples else None,
        "unlocked_longest_majority_slow_run_s": round(longest_slow_run, 3) if pacing_samples else None,
        "unlocked_non_majority_slow_samples_with_maximum": hitch_observations,
        "unlocked_non_majority_slow_sample_fraction_with_50ms_hitch": (
            hitch_samples / hitch_observations if hitch_observations else None),
        "measured_swap_calls": swap_calls,
        "swap_host_ms_per_call": swap_host_ms / swap_calls if swap_calls else None,
        "swap_host_max_ms": max(swap_host_maxima, default=None),
        "display_link_callbacks_per_second": distribution(display_rates),
        "display_link_mean_target_ms": distribution(display_targets),
        "display_link_target_samples": measured_targets,
        "display_link_target_over_20ms_fraction": slow_targets / measured_targets if measured_targets else None,
        "display_link_late_callback_fraction": late_callback_total / callback_total if callback_total else None,
        "display_link_max_late_ms": max(callback_max_late_ms, default=None),
        "renderer_queue_ms_per_call": distribution(queue),
        "renderer_execution_ms_per_call": distribution(execution),
        "renderer_execution_max_ms": max(execution_maxima, default=None),
        "renderer_queue_max_ms": max(queue_maxima, default=None),
    }


def metric_per_presentation(rows, key):
    measured = [(row[key], row["classified_presentations"]) for row in rows
                if number(row.get(key))]
    presentations = sum(count for _, count in measured)
    return sum(value for value, _ in measured) / presentations if presentations else None


def summarize(data, *, desktop=False):
    if len(data) > MAX_BYTES:
        raise ValueError("Log exceeds the recorder size bound")
    lines = data.splitlines(keepends=True)
    if not lines or len(lines) > 3602 or any(len(line) > MAX_LINE for line in lines):
        raise ValueError("Invalid log bounds")
    rows = []
    partial_tail = False
    for index, line in enumerate(lines):
        try:
            def invalid_constant(_):
                raise ValueError("Nonfinite JSON constant")
            row = json.loads(line, parse_constant=invalid_constant)
        except (ValueError, UnicodeError):
            if index == len(lines) - 1 and not line.endswith(b"\n"):
                partial_tail = True
                break
            raise ValueError("Malformed complete log row") from None
        if not isinstance(row, dict):
            raise ValueError("Expected a JSON object")
        rows.append(row)
    if not rows or rows[0].get("type") != "session" or rows[0].get("schema") != "nfsiise-session-v1":
        raise ValueError("Unsupported session schema")
    build = rows[0].get("build")
    if type(build) is not int or (build != 0 if desktop else not 0 < build < 1000000):
        raise ValueError("Invalid build")
    source = rows[0].get("source_commit")
    if "source_commit" in rows[0] and (not isinstance(source, str) or re.fullmatch("[0-9a-f]{40}", source) is None):
        raise ValueError("Invalid source commit")
    origin = rows[0].get("clock_origin_ns")
    if origin is not None and (type(origin) is not int or not 0 < origin < 2**64):
        raise ValueError("Invalid session clock origin")
    modes = ((None, "all"),) if desktop else ((False, "off"), (True, "on"))
    groups = {power: [] for power, _ in modes}
    windows = {power: [] for power, _ in modes}
    seen_ids = set()
    timed_seen = set()
    stable_cpu = {power: [] for power, _ in modes}
    stable_start = None
    previous = -1
    end = None
    gaps = 0
    count = 0
    timing_rows = []
    previous_timing = None
    previous_power = None
    previous_limit = None
    previous_render_size = None
    previous_trial = None
    trial_rows = []
    stable_intervals = {power: [] for power, _ in modes}
    for index, row in enumerate(rows[1:], start=1):
        if row.get("type") == "end":
            if index != len(rows) - 1 or partial_tail:
                raise ValueError("End record is not final")
            if row.get("reason") not in {"manual", "background", "window_changed", "time_limit", "write_error", "writer_backlog", "stopped"}:
                raise ValueError("Invalid end reason")
            if not number(row.get("elapsed_s")) or row["elapsed_s"] < previous:
                raise ValueError("Invalid end time")
            attempted = row.get("attempted_rows")
            if type(attempted) is not int or not count <= attempted <= 3600:
                raise ValueError("Invalid end row count")
            end = row
            continue
        if row.get("type") != "sample":
            raise ValueError("Unexpected row type")
        elapsed = row.get("elapsed_s")
        power = row.get("low_power_mode")
        identity = row.get("game_cpu_sample_id")
        valid_power = ("low_power_mode" in row and power is None) if desktop else type(power) is bool
        if not number(elapsed, 3600) or elapsed >= 3600 or elapsed <= previous or not valid_power:
            raise ValueError("Invalid sample time or power mode")
        if type(identity) is not int or not 0 <= identity < 2**64:
            raise ValueError("Invalid CPU window identity")
        trial_fields = ("transform_trial_requested", "transform_trial_generation", "transform_trial_interval_stable")
        present = [key in row for key in trial_fields]
        if any(present) and not all(present):
            raise ValueError("Incomplete transform trial provenance")
        trial = None
        if all(present):
            trial_mode, generation, stable = (row[key] for key in trial_fields)
            if (trial_mode not in ("unavailable", "baseline", "cache")
                    or type(generation) is not int or not 0 <= generation < 2**62
                    or type(stable) is not bool
                    or (trial_mode == "unavailable" and (generation != 0 or stable))
                    or (trial_mode != "unavailable" and generation == 0)
                    or (trial_mode == "baseline" and generation % 2 != 1)
                    or (trial_mode == "cache" and generation % 2 != 0)):
                raise ValueError("Invalid transform trial provenance")
            trial = (trial_mode, generation)
            if stable and (previous_trial is None or trial != previous_trial):
                raise ValueError("Invalid stable transform trial interval")
            if previous_trial is not None and generation < previous_trial[1]:
                raise ValueError("Transform trial generation went backwards")
            trial_rows.append((power, trial_mode, row, stable and previous >= 0
                               and elapsed - previous <= 2.5 and power == previous_power))
        timing = row.get("hd_timing_requested")
        if timing is not None and type(timing) is not bool:
            raise ValueError("Invalid HD timing mode")
        # Do not assign a transition interval to either visual mode. Old logs
        # omit the additive field and remain valid with unavailable mode.
        timing_rows.append((power, timing, row, count == 0 or timing == previous_timing))
        limit = row.get("frame_limit")
        render_size = (row.get("render_width"), row.get("render_height"))
        if (previous >= 0 and elapsed - previous <= 2.5
                and power == previous_power and timing == previous_timing and limit == previous_limit
                and render_size == previous_render_size and trial == previous_trial
                and (trial is None or row["transform_trial_interval_stable"] or trial[0] == "unavailable")):
            stable_intervals[power].append(row)
        else:
            stable_start = elapsed
        timed_start = row.get("game_cpu_sample_start_ns")
        timed_end = row.get("game_cpu_sample_end_ns")
        if timed_start is not None or timed_end is not None:
            if (type(timed_start) is not int or type(timed_end) is not int
                    or not 0 < timed_start < timed_end < 2**64):
                raise ValueError("Invalid CPU window timestamps")
            cpu = row.get("game_cpu_ms_per_frame")
            if (origin is not None and stable_start is not None and identity > 0
                    and identity not in timed_seen and number(cpu)
                    and origin + round(stable_start * 1e9) <= timed_start
                    and timed_end <= origin + round(elapsed * 1e9) + 50_000):
                timed_seen.add(identity)
                stable_cpu[power].append(cpu)
        previous_trial = trial
        previous_timing = timing
        previous_power = power
        previous_limit = limit
        previous_render_size = render_size
        if previous >= 0 and elapsed - previous > 2.5:
            gaps += 1
        previous = elapsed
        count += 1
        groups[power].append(row)
        cpu = row.get("game_cpu_ms_per_frame")
        if identity > 0 and identity not in seen_ids and number(cpu):
            windows[power].append(cpu)
            seen_ids.add(identity)
    if count > 3600:
        raise ValueError("Too many sample rows")
    group_key = "desktop" if desktop else "low_power_mode"
    schema = "nfsiise-desktop-session-summary-v1" if desktop else "nfsiise-session-summary-v1"
    result = {"schema": schema, "build": build,
              "samples": count, "last_sample_elapsed_s": previous if count else None,
              "has_end_record": end is not None,
              "clean_end_record": end is not None and end["reason"] not in {"write_error", "writer_backlog"} and end["attempted_rows"] == count,
              "ignored_incomplete_tail": partial_tail,
              "end_reason": end.get("reason") if end else None,
              "sampling_gaps_over_2_5s": gaps,
              "scope": "Sampled FPS and CPU windows; not exact race frame counts or measured energy",
              group_key: {}}
    for power, label in modes:
        samples = groups[power]
        def values(key, maximum=1e15):
            return [r[key] for r in samples if number(r.get(key), maximum)]
        batteries = values("battery_percent", 100)
        result[group_key][label] = {
            "samples": len(samples),
            **render_conditions(samples),
            "brightness": distribution(values("brightness", 1)),
            "thermal_state": distribution(values("thermal_state", 3)),
            "fps_observations": distribution(values("presentation_fps", 10000)),
            "game_cpu_ms_per_frame_unique_windows": distribution(windows[power]),
            "process_cpu_ms_interval": distribution(values("process_cpu_ms_interval")),
            "main_cpu_ms_interval": distribution(values("main_cpu_ms_interval")),
            "swap_intervals_count": sum(values("swap_intervals_count")) if values("swap_intervals_count") else None,
            "swap_intervals_over_20ms": sum(values("swap_intervals_over_20ms")) if values("swap_intervals_over_20ms") else None,
            "swap_interval_max_ms": max(values("swap_interval_max_ms"), default=None),
            "renderer_calls_interval": distribution(values("renderer_calls_interval")),
            "renderer_queue_ms_interval": distribution(values("renderer_queue_ms_interval")),
            "renderer_execution_ms_interval": distribution(values("renderer_execution_ms_interval")),
            "ram_mb": distribution(values("ram_mb")),
            "battery_first_observed_percent": batteries[0] if batteries else None,
            "battery_last_observed_percent": batteries[-1] if batteries else None,
            "battery_caution": "Coarse percentage; pooled mode samples may be noncontiguous. No energy or drain-rate inference."}
    if source is not None:
        result["source_commit"] = source
    result["stable_interval_comparison"] = {
        label: stable_interval_metrics(stable_intervals[power])
        for power, label in modes
    }
    race_intervals = {
        label: [row for row in stable_intervals[power]
                if frame_count(row.get("classified_presentations"))
                and 0 < row["classified_presentations"] <= 16384
                and frame_count(row.get("race_world_presentations"))
                and row["race_world_presentations"] == row["classified_presentations"]
                and number(row.get("interval_s"), 2.5)
                and row["interval_s"] * 10000 >= row["classified_presentations"]]
        for power, label in modes
    }
    result["race_world_interval_comparison"] = {}
    sample_positions = {id(row): index for index, row in enumerate(rows)}
    for label, rows in race_intervals.items():
        seconds = sum(row["interval_s"] for row in rows)
        presentations = sum(int(row["classified_presentations"]) for row in rows)
        renderer_rows = [row for row in rows
                         if number(row.get("renderer_calls_interval"))
                         and row["renderer_calls_interval"] > 0]
        batch_rows = [row for row in rows
                      if number(row.get("race_texture_slots")) and row["race_texture_slots"] == 4
                      and number(row.get("race_texture_batches"))]
        batch_modes = sorted({int(row["race_texture_slots"]) for row in rows
                              if number(row.get("race_texture_slots")) and row["race_texture_slots"] in (0, 4)})
        result["race_world_interval_comparison"][label] = {
            "samples": len(rows),
            **render_conditions(rows),
            "observed_race_seconds": round(seconds, 4),
            "observed_race_presentations": presentations,
            "overall_presentation_fps": presentations / seconds if seconds else None,
            "presentation_fps": distribution([
                row["classified_presentations"] / row["interval_s"] for row in rows]),
            "game_cpu_ms_per_frame_unique_windows": race_cpu_windows(rows, origin, sample_positions),
            "process_cpu_ms_per_presentation": metric_per_presentation(rows, "process_cpu_ms_interval"),
            "main_cpu_ms_per_presentation": metric_per_presentation(rows, "main_cpu_ms_interval"),
            "renderer_calls_per_presentation": metric_per_presentation(renderer_rows, "renderer_calls_interval"),
            "race_texture_slots_observed": batch_modes,
            "race_texture_batches_per_presentation": metric_per_presentation(batch_rows, "race_texture_batches"),
            "renderer_queue_ms_per_presentation": metric_per_presentation(renderer_rows, "renderer_queue_ms_interval"),
            "renderer_execution_ms_per_presentation": metric_per_presentation(renderer_rows, "renderer_execution_ms_interval"),
            **stable_interval_metrics(rows),
        }
    result["has_frame_content_counts"] = any(
        frame_count(row.get("classified_presentations")) and row["classified_presentations"] > 0
        for samples in groups.values() for row in samples
    )
    result["race_world_interval_scope"] = (
        "Only steady samples with a race-world draw in every classified presentation. "
        "A race-world draw can occur during replays or beneath an overlay. Older logs lack this count."
    )
    result["stable_interval_caution"] = (
        "Excludes the first sample, sampling gaps over 2.5 s and intervals ending at an observed power, timing-art, render-size or frame-lock change. "
        "Renderer values are per-call means within each interval. Compare matched race and graphics settings. "
        "Event-pump counts are foreground app polls, not measured kernel wakeups or idle timeout expirations. "
        "The 18 ms threshold is a near-60 FPS pacing indicator for the unlocked mode. A majority-slow sample has at least half its measured swaps above 18 ms. The longest run counts contiguous samples, not individual frames. The 50 ms hitch fraction counts unlocked samples outside majority-slow periods with a recorded swap maximum of at least 50 ms. Display-link rates describe main run-loop delivery, not displayed game frames. Swap spacing measures presentations. Swap-call duration is host elapsed time and can include display or driver waiting."
    )
    result["timestamped_game_cpu_in_stable_settings"] = {
        label: distribution(stable_cpu[power]) for power, label in modes
    }
    result["timestamped_game_cpu_scope"] = (
        "Unique complete engine CPU windows inside consecutive samples with stable settings. "
        "Older recordings may lack timestamps or a common clock origin."
    )
    result["timing_art_comparison"] = {}
    for power, power_label in modes:
        timing_modes = {}
        for mode, label in ((False, "original"), (True, "hd_requested"), (None, "unavailable")):
            selected = [r for p, m, r, stable in timing_rows if p == power and m is mode and stable]
            ids = set()
            cpu = []
            for row in selected:
                identity = row["game_cpu_sample_id"]
                value = row.get("game_cpu_ms_per_frame")
                if identity > 0 and identity not in ids and number(value):
                    ids.add(identity)
                    cpu.append(value)
            timing_modes[label] = {
                "stable_samples": len(selected),
                "fps_observations": distribution([r["presentation_fps"] for r in selected if number(r.get("presentation_fps"), 10000)]),
                "game_cpu_ms_per_frame_unique_windows": distribution(cpu)}
        result["timing_art_comparison"][power_label if desktop else "low_power_" + power_label] = timing_modes
    result["transform_trial_comparison"] = {
        label: {mode: {
            "stable_samples": len(selected := [row for p, m, row, stable in trial_rows if p == power and m == mode and stable]),
            "presentation_fps": distribution([row["presentation_fps"] for row in selected if number(row.get("presentation_fps"), 10000)]),
            **stable_interval_metrics(selected),
        } for mode in ("baseline", "cache")} for power, label in modes
    }
    result["transform_trial_caution"] = "Requested configuration only. Mode-change intervals excluded, including changes back between samples. Rolling FPS/CPU windows can overlap changes. Not a randomized performance or energy result."
    result["timing_art_caution"] = "Requested timing art only; unknown atlases fall back. First sample after mode changes excluded. Partial FPS/CPU windows are not energy measurements."
    return result


def compare_power_sessions(normal, low_power):
    off, on = summarize(normal), summarize(low_power)
    source = off.get("source_commit")
    if (not source or source != on.get("source_commit") or off["build"] != on["build"]
            or not off["clean_end_record"] or not on["clean_end_record"]):
        raise ValueError("Comparison needs complete sessions from the same source and build")
    compare_race = off["has_frame_content_counts"] or on["has_frame_content_counts"]
    conditions = []
    for report, label, other in ((off, "off", "on"), (on, "on", "off")):
        mode = (report["race_world_interval_comparison"] if compare_race else report["low_power_mode"])[label]
        if compare_race and not mode["samples"]:
            raise ValueError("Comparison needs steady race-world samples in both recordings")
        if (not mode["samples"] or report["low_power_mode"][other]["samples"]
                or mode["frame_limits"] != [0] or len(mode["render_sizes"]) != 1
                or not mode["complete_render_conditions"]):
            raise ValueError("Comparison needs steady power mode, a fixed render size and the 30 FPS lock off")
        conditions.append(mode)
    if conditions[0]["render_sizes"] != conditions[1]["render_sizes"]:
        raise ValueError("Comparison requires matching render sizes")

    trial_modes = conditions[0]["transform_trial_modes"]
    if len(trial_modes) != 1 or trial_modes != conditions[1]["transform_trial_modes"]:
        raise ValueError("Comparison requires matching, steady transform trial settings")

    timing_art = conditions[0]["timing_art_modes"]
    if len(timing_art) != 1 or timing_art != conditions[1]["timing_art_modes"]:
        raise ValueError("Comparison requires matching, steady timing artwork settings")

    def metrics(report, label):
        mode = report["low_power_mode"][label]
        pacing = report["race_world_interval_comparison" if compare_race else "stable_interval_comparison"][label]
        return {
            "median_sample_fps": (pacing["presentation_fps"] if compare_race else mode["fps_observations"])["median"],
            "overall_presentation_fps": pacing.get("overall_presentation_fps"),
            "median_game_cpu_ms": (pacing if compare_race else mode)["game_cpu_ms_per_frame_unique_windows"]["median"],
            "process_cpu_ms_per_presentation": pacing.get("process_cpu_ms_per_presentation"),
            "main_cpu_ms_per_presentation": pacing.get("main_cpu_ms_per_presentation"),
            "renderer_calls_per_presentation": pacing.get("renderer_calls_per_presentation"),
            "renderer_queue_ms_per_presentation": pacing.get("renderer_queue_ms_per_presentation"),
            "renderer_execution_ms_per_presentation": pacing.get("renderer_execution_ms_per_presentation"),
            "renderer_execution_max_ms": pacing["renderer_execution_max_ms"],
            "renderer_queue_max_ms": pacing["renderer_queue_max_ms"],
            "median_display_callbacks_per_second": pacing["display_link_callbacks_per_second"]["median"],
            "median_display_target_ms": pacing["display_link_mean_target_ms"]["median"],
            "display_link_target_samples": pacing["display_link_target_samples"],
            "display_link_target_over_20ms_fraction": pacing["display_link_target_over_20ms_fraction"],
            "display_link_late_callback_fraction": pacing["display_link_late_callback_fraction"],
            "display_link_max_late_ms": pacing["display_link_max_late_ms"],
            "mean_swap_host_ms": pacing["swap_host_ms_per_call"],
            "foreground_event_pumps_per_second": pacing["foreground_event_pumps_per_second"],
            **{key: pacing[key] for key in (
                "main_wait_calls_per_second", "main_wait_elapsed_ms_per_call", "main_wait_max_ms",
                "main_wait_timed_out_fraction", "main_wait_handled_source_fraction")},
            "fraction_swaps_over_60fps_budget": pacing["unlocked_swap_fraction_over_60fps_budget"],
            "fraction_swaps_over_18ms": pacing["unlocked_swap_fraction_over_18ms"],
            "majority_slow_sample_fraction": pacing["unlocked_majority_slow_sample_fraction"],
            "longest_majority_slow_run_s": pacing["unlocked_longest_majority_slow_run_s"],
            "non_majority_slow_sample_fraction_with_50ms_hitch": (
                pacing["unlocked_non_majority_slow_sample_fraction_with_50ms_hitch"]),
        }

    left, right = metrics(off, "off"), metrics(on, "on")
    return {
        "schema": "nfsiise-power-comparison-v1", "build": off["build"], "source_commit": source,
        "render_size": conditions[0]["render_sizes"][0], "timing_art_mode": timing_art[0],
        "comparison_scope": "race_world" if compare_race else "whole_session",
        "low_power_off": off, "low_power_on": on,
        "paired_metrics": {"low_power_off": left, "low_power_on": right},
        "low_power_on_minus_off": {
            key: right[key] - value if value is not None and right[key] is not None else None
            for key, value in left.items()
        },
        "scope": ("Confirm matched track, cars, graphics and driving separately. "
                  "Process and main-thread CPU time per presentation includes work outside the game thread. "
                  "Renderer times sum host queue wait and host execution separately, and do not measure GPU time. "
                  "Battery percentage and thermal conditions are context, not an energy measurement."),
    }


def read_bounded(path):
    with path.open("rb") as stream:
        return stream.read(MAX_BYTES + 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path, help="session log, or the Low Power Mode off log for comparison")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--compare-low-power", type=Path, help="matching Low Power Mode on log")
    mode.add_argument("--desktop", action="store_true", help="summarize a local desktop recording")
    args = parser.parse_args()
    try:
        data = read_bounded(args.log)
        report = (compare_power_sessions(data, read_bounded(args.compare_low_power))
                  if args.compare_low_power else summarize(data, desktop=args.desktop))
        print(json.dumps(report, indent=2, allow_nan=False))
    except (OSError, ValueError):
        parser.exit(1, "Unable to summarize: missing, unsupported, malformed or unmatched recorder log.\n")


if __name__ == "__main__":
    main()
