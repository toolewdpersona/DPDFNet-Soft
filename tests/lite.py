"""Compare the standalone Lite bundle with the full plugin on its DPDFNet2 HR INT8 path."""
from pathlib import Path
import json
import re
import struct
import sys
import numpy as np
from pedalboard import load_plugin
from regression import check_bypass_ring, check_rate, component_state, render


def processor_id(contents):
    text = (contents / "Resources/moduleinfo.json").read_text(encoding="utf-8-sig")
    # The Steinberg manifest permits trailing commas.
    info = json.loads(re.sub(r",\s*([}\]])", r"\1", text))
    return next(c["CID"] for c in info["Classes"] if c["Category"] == "Audio Module Class")


def main():
    lite_path, full_path = (Path(arg).resolve() for arg in sys.argv[1:])
    resources = lite_path.parents[1] / "Resources"
    assert [p.name for p in resources.glob("*.weights.f32")] == ["dpdfnet2_48khz_hr.weights.f32"]
    assert not list(resources.glob("*.onnx")) and not (resources / "onnxruntime.dll").exists()
    assert processor_id(lite_path.parents[1]) != processor_id(full_path.parents[1])
    lite = load_plugin(str(lite_path))
    full = load_plugin(str(full_path))
    assert lite.name == "DPDFNet Soft Lite" and full.name == "DPDFNet Soft"
    assert set(lite.parameters) == {"bypass"}
    for rate in (16000, 44117, 48000, 96000):
        check_rate(lite, rate)
    check_bypass_ring(lite)
    rng = np.random.default_rng(814)
    samples = rng.normal(0, .05, (2, 96000)).astype("float32")
    largest = 0.
    for rate, block in ((48000, 480), (44100, 137)):
        for removed in (0, 1):
            # Lite must pin the family/backend even when loading settings from another model.
            def state(family, backend):
                return component_state(struct.pack("<i7fBB", 11, 20., 100., family, 1., 3., 0., backend, removed, 0) + bytes(1))
            lite.raw_state = state(0., 0.)
            full.raw_state = state(1., 1.)
            actual = render(lite, samples, rate, block)
            expected = render(full, samples, rate, block)
            assert lite.reported_latency_samples == full.reported_latency_samples
            np.testing.assert_allclose(actual, expected, rtol=0., atol=1e-6)
            largest = max(largest, float(np.max(np.abs(actual - expected))))
    print(f"PASS separate plugin IDs, bundle contents, sample rates, bypass, clean and removed outputs; max sample difference {largest:g}")


if __name__ == "__main__":
    main()
