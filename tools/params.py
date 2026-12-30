"""params.py - the parameter list for the skin, read from the plugin's own dump (build/params.json, written by the SDK build)."""
import json
import os

PATH = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build", "params.json")
with open(PATH, encoding="utf-8") as f:
    DUMP = json.load(f)
PARAMS = DUMP["params"]
NAMES = [p["name"] for p in PARAMS]
CHOICES = {p["name"]: p["choices"] for p in PARAMS if p["kind"] == "choice"}
BOOLS = [p["name"] for p in PARAMS if p["kind"] == "bool"]
DEFAULTS = {p["name"]: p["default"] for p in PARAMS}
TEXTS = {p["name"]: p["display"] for p in PARAMS}
IDS = [p["id"] for p in PARAMS]

# Q-Link columns, top to bottom (BENT's are in bent_spec)
# the first column is the pedal's four white knobs, read top to bottom
COLUMNS = [["Rate", "Line 1", "Line 2", "Mix"], ["Scale", "Steps", "Direction", "Clock"], ["Glide", "Feedback", "Tone", "Level"]]
RANDOM = [["Rnd Line 1", "Chance Line 1", "Rnd Line 2", "Chance Line 2"], ["Rnd Length", "Chance Length", "Rnd Mix", "Chance Mix"],
          ["Rnd Fbk", "Chance Fbk", "Rnd Glide", "Chance Glide"], ["Alt Every", "Glide Type", "Sense", "Width"]]
LANES = ["Line 1", "Line 2", "Length", "Mix", "Fbk", "Glide", "Alt 1", "Alt 2"]
LANE_TITLES = ["LINE 1", "LINE 2", "LENGTH", "MIX", "FEEDBACK", "GLIDE", "ALT LINE 1", "ALT LINE 2"]


def step_names(lane):
    return ["%s Step %d" % (LANES[lane], i + 1) for i in range(16)]
