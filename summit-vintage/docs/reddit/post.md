**Title:** I modded my Summit's firmware so Diverge and Drift behave like a real analog poly (open source, built on gipfel_mpe)

---

**How it started**

When I saw [gipfel_mpe](https://github.com/michaelkollmann/gipfel_mpe), the open-source MPE mod for the Summit, I realized the Summit firmware can actually be patched. Around the same time I read a comment saying that the Summit's Diverge and Drift apply the same amount in every octave, while on a real analog synth the detuning grows or shrinks depending on where you play. That got me thinking: is there enough data on how a Prophet-5 or an Oberheim really drifts to emulate it properly?

**What the stock firmware does** (read from the firmware itself, with gipfel's tools)

- **Diverge:** a fixed table of 48 small random offsets (one per oscillator per voice), multiplied by the knob. Voices 9–16 reuse the values of voices 1–8. It's the same number of cents in every octave.
- **Drift:** one slow random value per part and per oscillator, **shared by all voices**. It picks a new target every 10–16 seconds and glides to it. So the whole chord goes up and down together instead of each voice wandering on its own.
- **Filter Diverge:** voices simply alternate brighter/darker, voice by voice.

**What I wanted to improve**

Make those same knobs behave like a real VCO poly: every voice with its own small calibration errors, each one drifting on its own, and errors that depend on the octave.

**What the mod does now**

- **Per-voice drift:** each voice and oscillator moves on its own: temperature (slow for the whole synth, faster per voice, with more effect on high notes) plus a slow random drift.
- **Errors that depend on the octave:** each oscillator has a slightly wrong volt/octave scale, so the error grows as you move away from C4, up or down. Very high notes go slightly flat, like a real oscillator.
- **16 unique voices:** no more 8 repeated. The character is fixed, so every voice sounds the same way every time you power on, like a real instrument.
- **Realistic Filter Diverge:** a random spread per voice instead of the alternating pattern.
- **Per-voice level:** with Diverge up, each voice is a tiny bit quieter or louder than the others (up to 0.8 dB at Diverge 32), and the mod envelopes reach a bit less far on some voices (up to 2%).
- **Knob scale:** 32 = a typical, well-kept instrument; 64 = twice that; 127 = a very neglected one. **At 0 it's exactly stock.**

What I could not do: per-voice envelope times. The Summit sends envelope times once per part, not per voice, so changing them would mean sending new messages to the sound engine. I didn't want that risk.

Numbers come from the AS3340 datasheet (the CEM3340 clone), the Prophet-5 service manual as cited by the Profit-5 emulation, and the OB-Xf emulation for the level spread. I couldn't find a systematic measurement of a real Prophet or Oberheim, so some values are estimates, and they're marked as such in the docs.

**Stock vs mod**

[chart: stock-vs-vintage.png]

Top: a C major chord held for 32 seconds. On stock, all three voices go up and down together (stock's drift is random too; in this capture it happened to go up). With the mod, each one moves on its own. Bottom: one voice played across the keyboard. On stock, the offset is the same in every octave. With the mod, it grows away from C4. Both measured in gipfel's Summit simulator running the official 2.2 firmware.

**Safety**

- With Diverge and Drift at 0 the sound is identical to stock (tested).
- No new messages to the sound engine. The mod writes into the firmware's own Diverge table and slightly lowers the envelope peaks the firmware already sends at each note (never above stock).
- Integer code only, about 2.5 KB, around 0.5% CPU in the simulator.
- Tested in gipfel's simulator with the official firmware, and gipfel's own MPE test suite still passes with MPE + this mod (only the boot label differs).
- You build it yourself from the official firmware with gipfel's tools. No Novation firmware is included. This is unofficial and not affiliated with Novation. Use it at your own risk, back up your patches, and read gipfel's recovery steps first.

I built it with Claude Code (AI) doing most of the research and coding, and I tested it on my own Summit.

**How it sounds**

I flashed it and listened, and I really feel the difference. Pads breathe now when Drift and Diverge are up. It feels alive.

Code and install guide: https://github.com/tomasruffo/summit-vintage-mod
