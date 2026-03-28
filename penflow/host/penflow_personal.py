"""
penflow_personal.py — personalized correction + habit tracking engine

Data stored in PERSONAL_DIR (default: same folder as this file):
  corrections.jsonl   — every recognition event + user correction (append-only)
  model.json          — learned overrides: feature_key → best_text
  habits.json         — aggregated stats for analysis

Workflow:
  1. Every recognize_strokes() call logs its result via record_event()
  2. User can correct a wrong result by pressing Backspace+typing, OR by calling
     correct_last() from a hotkey (see penflow_ink.py integration)
  3. load_model() / _apply_personal() override merge output based on past corrections
  4. analyze_habits() prints a session summary on exit

Feature key:
  A short string that fingerprints the stroke geometry — used to look up past
  corrections for the same shape. Format:
    "N{n_strokes}_A{aspect_bucket}_T{type_signature}"
  Example: "N1_A0_Tv" = 1 stroke, very narrow, vertical → likely "l" or "1"

  This is intentionally coarse: exact pixel coords vary every write, but the
  topology (stroke count + aspect + type) is stable for one person's handwriting.
"""

import json, os, time, hashlib
from collections import defaultdict

# ── storage ────────────────────────────────────────────────────────────────────
PERSONAL_DIR = os.path.dirname(os.path.abspath(__file__))
CORRECTIONS_FILE = os.path.join(PERSONAL_DIR, "corrections.jsonl")
MODEL_FILE       = os.path.join(PERSONAL_DIR, "model.json")
HABITS_FILE      = os.path.join(PERSONAL_DIR, "habits.json")

# ── in-memory state ────────────────────────────────────────────────────────────
_model: dict = {}        # feature_key → {"text": str, "count": int, "confidence": float}
_last_event: dict = {}   # the most recent logged event (for correction)
_session: list = []      # all events this session


def load():
    """Load model from disk. Call once at startup."""
    global _model
    if os.path.exists(MODEL_FILE):
        try:
            with open(MODEL_FILE) as f:
                _model = json.load(f)
        except (json.JSONDecodeError, OSError):
            _model = {}


def _save_model():
    with open(MODEL_FILE, "w") as f:
        json.dump(_model, f, indent=2)


# ── feature key ────────────────────────────────────────────────────────────────

def feature_key(features: dict) -> str:
    """
    Stable fingerprint for stroke geometry.
    Coarse enough to match the same letter written slightly differently.
    """
    n  = features.get("n_strokes", 0)

    aspect = features.get("aspect", 0.0)
    if aspect < 0.15:
        ab = "0"    # extremely narrow (l, 1, i)
    elif aspect < 0.5:
        ab = "1"    # narrow-tall (H, b, d, h)
    elif aspect < 1.2:
        ab = "2"    # roughly square (e, o, a, c)
    else:
        ab = "3"    # wide (m, w, -)

    types = features.get("stroke_types", [])
    type_sig = "".join(t[0] for t in types)   # e.g. "ccvvc" for Hello

    return f"N{n}_A{ab}_T{type_sig}"


# ── event logging ──────────────────────────────────────────────────────────────

def record_event(features: dict, ocr: str, vec: str, merged: str, ink_data: list):
    """
    Log a recognition event.
    ink_data: list of decimated xy-only stroke lists (from _prepare_ink).
    """
    global _last_event

    fkey = feature_key(features)
    ts   = time.time()

    # Compact stroke signature for pattern matching (not full coords — too large)
    # Store centroid + bounding-box per stroke as a lightweight fingerprint
    strokes_sig = []
    for s in ink_data:
        if not s: continue
        xs = [p[0] for p in s]; ys = [p[1] for p in s]
        strokes_sig.append({
            "n": len(s),
            "cx": round((min(xs)+max(xs))/2, 1),
            "cy": round((min(ys)+max(ys))/2, 1),
            "w":  round(max(xs)-min(xs), 1),
            "h":  round(max(ys)-min(ys), 1),
        })

    event = {
        "ts":       ts,
        "fkey":     fkey,
        "ocr":      ocr,
        "vec":      vec,
        "merged":   merged,
        "correct":  None,        # filled in by correct_last()
        "features": {
            "n_strokes":    features.get("n_strokes"),
            "aspect":       round(features.get("aspect", 0), 3),
            "stroke_types": features.get("stroke_types", []),
        },
        "strokes_sig": strokes_sig,
    }

    _last_event = event
    _session.append(event)

    # Append to corrections log
    try:
        with open(CORRECTIONS_FILE, "a") as f:
            f.write(json.dumps(event) + "\n")
    except OSError:
        pass

    return fkey


def correct_last(correct_text: str):
    """
    Call this when the user indicates the last recognition was wrong.
    correct_text: what the user actually wrote.
    Updates both the log and the model.
    """
    if not _last_event:
        return

    _last_event["correct"] = correct_text

    # Rewrite the last line in corrections file with the correction
    _rewrite_last_correction(correct_text)

    # Update model
    fkey = _last_event["fkey"]
    _update_model(fkey, correct_text, was_wrong=True,
                  ocr=_last_event["ocr"], vec=_last_event["vec"])

    print(f"[personal] correction recorded: {_last_event['merged']!r} -> {correct_text!r}")
    print(f"[personal] model updated for key {fkey!r}")


def confirm_last():
    """
    Call this when the user confirms the last recognition was correct.
    Reinforces the model without needing an explicit correction.
    """
    if not _last_event:
        return
    fkey   = _last_event["fkey"]
    merged = _last_event["merged"]
    _update_model(fkey, merged, was_wrong=False,
                  ocr=_last_event["ocr"], vec=_last_event["vec"])


def _update_model(fkey: str, correct: str, was_wrong: bool, ocr: str, vec: str):
    """Update the personal model for a feature key."""
    if not correct:
        return

    entry = _model.get(fkey, {"text": correct, "count": 0, "confidence": 0.5,
                               "ocr_right": 0, "vec_right": 0, "total": 0})
    entry["total"] += 1
    if was_wrong:
        if entry.get("text") == correct:
            # Consistent correction to same text — build confidence
            entry["confidence"] = min(1.0, entry["confidence"] + 0.20)
        else:
            # Contradictory correction — reset confidence
            entry["confidence"] = 0.3
    else:
        # Confirmed correct — small boost
        entry["confidence"] = min(1.0, entry["confidence"] + 0.05)

    # Track which engine tends to be right for this shape
    if ocr == correct:
        entry["ocr_right"] = entry.get("ocr_right", 0) + 1
    if vec == correct:
        entry["vec_right"] = entry.get("vec_right", 0) + 1

    # If we've seen 3+ corrections pointing to same text, trust it
    if was_wrong:
        if entry.get("text") == correct:
            entry["count"] = entry.get("count", 0) + 1
        else:
            # New correction contradicts old — reset
            entry["text"]  = correct
            entry["count"] = 1
    else:
        entry["count"] = entry.get("count", 0) + 1

    _model[fkey] = entry
    _save_model()


def _rewrite_last_correction(correct_text: str):
    """Update the last line of corrections.jsonl with the correction."""
    try:
        with open(CORRECTIONS_FILE, "r") as f:
            lines = f.readlines()
        if lines:
            last = json.loads(lines[-1])
            last["correct"] = correct_text
            lines[-1] = json.dumps(last) + "\n"
            with open(CORRECTIONS_FILE, "w") as f:
                f.writelines(lines)
    except (OSError, json.JSONDecodeError):
        pass


# ── personal model application ─────────────────────────────────────────────────

def apply_personal(fkey: str, ocr: str, vec: str, merged: str) -> str:
    """
    Check if the personal model has a high-confidence override for this shape.
    Returns overridden text, or merged unchanged if no strong override exists.
    """
    entry = _model.get(fkey)
    if not entry:
        return merged

    conf  = entry.get("confidence", 0.0)
    count = entry.get("count", 0)
    text  = entry.get("text", "")

    # Only override if: seen 3+ times AND confidence > 0.7
    if count >= 3 and conf >= 0.7 and text:
        if text != merged:
            print(f"[personal] override {merged!r} -> {text!r} "
                  f"(key={fkey!r}, count={count}, conf={conf:.2f})")
        return text

    # Soft hint: if model says OCR tends to be right for this shape, boost OCR
    total = entry.get("total", 1)
    if total >= 3:
        ocr_rate = entry.get("ocr_right", 0) / total
        vec_rate = entry.get("vec_right", 0) / total
        if ocr_rate > 0.7 and ocr:
            return ocr
        if vec_rate > 0.7 and vec:
            return vec

    return merged


# ── habits analysis ────────────────────────────────────────────────────────────

def analyze_habits():
    """
    Print session summary and write habits.json.
    Call on exit (Ctrl+C in penflow_ink.py main).
    """
    if not _session:
        return

    total     = len(_session)
    corrected = sum(1 for e in _session if e.get("correct") is not None)
    ocr_wins  = sum(1 for e in _session
                    if e["ocr"] and e["ocr"] == (e.get("correct") or e["merged"]))
    vec_wins  = sum(1 for e in _session
                    if e["vec"] and e["vec"] == (e.get("correct") or e["merged"]))
    both_agree = sum(1 for e in _session
                     if e["ocr"] and e["vec"] and e["ocr"] == e["vec"])

    # Per-key error rates
    key_errors: dict = defaultdict(lambda: {"total": 0, "wrong": 0, "corrections": []})
    for e in _session:
        k = e["fkey"]
        key_errors[k]["total"] += 1
        c = e.get("correct")
        if c is not None and c != e["merged"]:
            key_errors[k]["wrong"] += 1
            key_errors[k]["corrections"].append((e["merged"], c))

    print("\n[personal] -- session habits ------------------------------")
    print(f"  events:       {total}")
    print(f"  corrections:  {corrected}  ({100*corrected//max(total,1)}% error rate)")
    print(f"  OCR wins:     {ocr_wins}/{total}")
    print(f"  Vector wins:  {vec_wins}/{total}")
    print(f"  Both agreed:  {both_agree}/{total}")

    if key_errors:
        print("  problem shapes:")
        for k, v in sorted(key_errors.items(), key=lambda x: -x[1]["wrong"]):
            if v["wrong"] > 0:
                examples = " ".join(f"{a!r}->{b!r}" for a,b in v["corrections"][:3])
                print(f"    {k}: {v['wrong']}/{v['total']} wrong  {examples}")

    print("[personal] --------------------------------------------------\n")

    # Write habits summary
    habits = {
        "last_session": time.strftime("%Y-%m-%dT%H:%M:%S"),
        "total_events": total,
        "error_rate":   round(corrected / max(total, 1), 3),
        "ocr_win_rate": round(ocr_wins  / max(total, 1), 3),
        "vec_win_rate": round(vec_wins  / max(total, 1), 3),
        "agree_rate":   round(both_agree/ max(total, 1), 3),
        "per_key": {k: dict(v) for k, v in key_errors.items()},
        "model_size": len(_model),
    }
    try:
        existing = {}
        if os.path.exists(HABITS_FILE):
            with open(HABITS_FILE) as f:
                existing = json.load(f)
        # Accumulate total events across sessions
        habits["lifetime_events"] = existing.get("lifetime_events", 0) + total
        with open(HABITS_FILE, "w") as f:
            json.dump(habits, f, indent=2)
    except OSError:
        pass
