local synth = require("string_synth")

print("Initializing Orchestral String Synth...")
synth.init()

local function sleep(n)
    local start = os.time()
    while os.time() < start + n do end
end

print("Playing an A Minor Chord (Polyphony test)...")
synth.play_note({frequency = 220.0, amplitude = 0.5, pan = 0.2}) -- A3 (Left)
synth.play_note({frequency = 261.63, amplitude = 0.5, pan = 0.5, cutoff = 0.2}) -- C4 (Center)
synth.play_note({frequency = 329.63, amplitude = 0.5, pan = 0.8, vibrato_depth = 5.0}) -- E4 (Right)
sleep(3)

print("Stopping all notes...")
synth.stop_all()
sleep(1)

print("Testing Delay Effect (Long tail)...")
-- time (sec), feedback (0-1), mix (0-1)
synth.set_delay(0.4, 0.6, 0.4)
synth.play_note({frequency = 440.0, amplitude = 0.6, pan = 0.5})
sleep(4)

print("Testing Reverb Effect (Large Hall)...")
synth.set_delay(0, 0, 0) -- Turn off delay for now
-- room_size (0-1), damp (0-1), mix (0-1)
synth.set_reverb(0.8, 0.2, 0.5)
synth.play_ensemble(440.0, 4, 1.0)
sleep(5)

print("Stopping all notes...")
synth.stop_all()
sleep(1)

print("Playing an Ensemble A4 (Detuning/Chorus effect)...")
-- freq, voice_count, detune_hz
synth.play_ensemble(440.0, 8, 2.0)
sleep(4)

print("Adding a low C2 drone ensemble...")
synth.play_ensemble(65.41, 4, 1.0)
sleep(4)

synth.stop_all()
synth.stop()
print("Done.")
