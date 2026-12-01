"""Run against the installed or newly built VST3 binary."""
from pathlib import Path
import struct
import sys
import numpy as np
from pedalboard import load_plugin


def render(effect, samples, rate, size):
    # Exercise a running stream. Hosts discover latency during prepareToPlay.
    # Prime with silence before measuring, then supply the tail ourselves.
    shape = samples.shape[:-1]
    effect(np.zeros((*shape, int(rate*.3)), dtype="float32"), rate, buffer_size=size, reset=True)
    latency = effect.reported_latency_samples
    fill = np.zeros((*shape, latency + size), dtype="float32")
    data = np.concatenate((samples, fill), axis=-1)
    output = effect(data, rate, buffer_size=size, reset=False)
    assert output.shape[-1] == data.shape[-1], (rate, size, output.shape, data.shape)
    return output[..., latency:latency + samples.shape[-1]]


def check_rate(effect, rate):
    rng = np.random.default_rng(42)
    n = int(rate * 1.4)
    t = np.arange(n) / rate
    # Voiced syllables with varying pitch and three vowel formants.
    pitch = 128 + 18*np.sin(2*np.pi*2.7*t)
    phase = 2*np.pi*np.cumsum(pitch) / rate
    signal = np.zeros(n)
    for h in range(1, min(32, int(rate/2/150))):
        hz = pitch * h
        amplitude = (.3/h + np.exp(-((hz-650)/130)**2) +
                     .6*np.exp(-((hz-1380)/180)**2) + .3*np.exp(-((hz-2500)/240)**2))
        signal += amplitude*np.sin(h*phase)
    signal = (.09*signal*(.15+.85*np.sin(2*np.pi*2*t)**2)).astype("float32")
    noise = rng.normal(0, .02, n).astype("float32")
    signal[:n//2] = noise[:n//2]
    stereo = np.stack((signal + noise, signal - noise))
    effect.bypass = False
    result = render(effect, stereo, rate, 137)
    mono = stereo.mean(axis=0)
    reference = render(effect, mono, rate, 512)
    assert np.isfinite(result).all()
    np.testing.assert_array_equal(result[0], result[1])
    np.testing.assert_allclose(result[0], reference.ravel(), atol=2e-6, rtol=2e-5)
    quiet = slice(int(rate*.3), int(rate*.6))
    assert np.mean(result[0, quiet]**2) < .25*np.mean(mono[quiet]**2)
    assert np.max(np.abs(result[0, n*3//4:])) > .0001
    anti = np.stack((noise, -noise))
    assert np.max(np.abs(render(effect, anti, rate, 251))) < 1e-6
    effect.bypass = True
    np.testing.assert_array_equal(render(effect, stereo, rate, 251), stereo)
    print(f"{rate:g} Hz: stereo, downmix, suppression, bypass; latency {effect.reported_latency_samples} samples")


def component_state(payload):
    # Same six-bit, least-significant-first encoding used by JUCE MemoryBlock.
    alphabet = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+"
    bits = int.from_bytes(payload, "little")
    text = "".join(alphabet[(bits >> i) & 63] for i in range(0, 8 * len(payload), 6))
    xml = f"<VST3PluginState><IComponent>{len(payload)}.{text}</IComponent></VST3PluginState>".encode()
    return b"VC2!" + struct.pack("<I", len(xml)) + xml + b"\0"


def check_editor_state(plugin):
    uid = b"0123456789abcdef0123456789abcdef"
    noise = np.random.default_rng(42).normal(0, .04, 48000).astype("float32")
    for fast in (0, 1):
        for family in (0, 1):
            values = (0., 100., family, 0., 0., 0., fast)
            legacy = struct.pack("<i7fB", 9, *values, 0) + uid + bytes(1)
            plugin.raw_state = component_state(legacy)
            saved = plugin.raw_state
            clean = render(plugin, noise, 48000, 256).ravel()
            assert np.isfinite(clean).all() and np.mean(clean[24000:]**2) < .25*np.mean(noise**2)
            removed = struct.pack("<i7fBB", 11, *values, 1, 0) + uid + bytes(1)
            plugin.raw_state = component_state(removed)
            residual = render(plugin, noise, 48000, 256).ravel()
            np.testing.assert_allclose(clean + residual, noise, atol=1e-5)
            plugin.raw_state = saved
            assert plugin.raw_state == saved
    # Gain and strength remain editable through the editor state.
    params = struct.pack("<i7fBB", 11, 0., 0., 1., 0., 6., 0., 1., 0, 0)
    plugin.raw_state = component_state(params + bytes(1))
    np.testing.assert_allclose(render(plugin, noise, 48000, 137).ravel(), noise*10**(.3), atol=1e-5)
    for off in (False, True):
        plugin.raw_state = component_state(struct.pack("<iB", 0x44504631, off))
        assert plugin.bypass == off
    print("PASS four models, removed sound, private settings, gain, legacy states")


def check_bypass_ring(plugin):
    # Cover blocks larger than the latency ring and a mono/stereo layout change.
    plugin.bypass = True
    for rate, channels in ((48000, 1), (44100, 2), (96000, 1), (48000, 2)):
        data = np.random.default_rng(16).normal(0, .1, (channels, rate)).astype("float32")
        data[:, 100:103] = [np.nan, np.inf, -np.inf]
        expected = np.where(np.isfinite(data), data, 0)
        np.testing.assert_array_equal(render(plugin, data, rate, 8192), expected)


def main():
    plugin = load_plugin(str(Path(sys.argv[1]).resolve()))
    assert set(plugin.parameters) == {"bypass"}
    for rate in (8000, 16000, 22050, 32000, 44100, 44117, 44100.5, 48000, 88200, 96000, 176400, 192000):
        check_rate(plugin, rate)
    for value in (False, True):
        plugin.bypass = value
        state = plugin.raw_state
        plugin.bypass = not value
        plugin.raw_state = state
        assert plugin.bypass == value
    probe = np.random.default_rng(1).normal(0, .015, (2, 24000)).astype("float32")
    plugin.bypass = True
    plugin(probe, 48000, reset=True)
    for bypass in (False, True, False):
        plugin.bypass = bypass
        out = plugin(probe, 48000, reset=False)
        assert np.isfinite(out).all()
        if bypass:
            lag = plugin.reported_latency_samples
            np.testing.assert_array_equal(out[:, lag+500:], probe[:, 500:-lag])
        else:
            np.testing.assert_array_equal(out[0, -1000:], out[1, -1000:])
    check_bypass_ring(plugin)
    check_editor_state(plugin)
    print("PASS single host parameter, state restore, live bypass transitions")


if __name__ == "__main__":
    main()
