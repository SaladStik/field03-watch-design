# How to use it

A step-by-step guide to the Flipper-style prototype. For wiring see [WIRING.md](WIRING.md); for
build and upload see the [README](README.md).

## 1. The controls

| Control | What it does |
|---|---|
| **Encoder rotate** | Move through lists, change values, switch between two buttons on a screen. Lists wrap around. |
| **Encoder press** | Select the highlighted item, press the highlighted button, or finish an edit. |
| **Receive button** | Start receiving in the current mode. On a result screen it works as Retry. |
| **Transmit button** | Replay the highlighted recording. |

The Receive and Transmit buttons are optional shortcuts: everything can also be done with the
encoder alone.

On two-button screens (for example **[Save] [Retry]**) the inverted button is the selected one.
Rotate to switch, press to confirm.

## 2. Main menu

On power-up a BIOS-style loading screen checks each part (MIPS core, settings, clock, controls,
IR, CC1101: `NONE` means no radio was found), then a two-second 80s boot animation plays, warps into the sun and switches on the main menu
like an old CRT (sun rising over a neon-style grid, the
logo dropping in, `MIPS32 ONLINE`), then you see the watch face:

```
MIMIC MK1
 10:08              <- large clock
--------------------
[IR]  RF   CLOCK
SELECT TOOL
```

The colon blinks every second and the dotted line under the clock fills up as the minute passes.
The whale on the right (sunglasses, leather jacket) is just for style: he breathes, blows his
spout and catches the light while you're on this screen.

Rotate to move the highlight between **IR** (IR Tools), **RF** (RF Tools) and **CLOCK** (set the
time), press to enter. Pressing the **Receive button** here starts receiving in the
highlighted mode directly.

If a module is missing (for example no CC1101), the menus still open. Only the screens that need
that module report a problem.

### Screen sleep

After 10 seconds with no input the screen switches off like an old CRT (the picture squashes into
a line, shrinks to a dot and blinks out) and the OLED is powered down. Turn the knob or press any
button to switch it back on; that first input only wakes the screen. Recording and other
background work keep running while it is off. The timeout is `SCREEN_IDLE_MS` in `src/config.h`
(10 s is short, for testing).

## 3. IR Tools

### Record a signal

1. Choose **IR Tools > + New Recording** (or press the **Receive button** in the IR menu).
2. The screen says `Waiting for signal...`. Point the remote at the IR receiver and press one
   button.
3. The screen shows `SIGNAL DETECTED` with the protocol and the address and command. For a remote
   the firmware cannot name, it shows `Protocol: RAW` and a pulse count instead.
4. Rotate to **Save** or **Retry** and press.
   - **Save** stores it in the next free slot and puts the cursor on it.
   - **Retry** listens again.
5. Choose **Cancel** while waiting to go back without saving.

Only the first signal is taken, so holding the remote button cannot create extra recordings.

### Replay a signal

- **From the list:** highlight a saved slot and press the **Transmit button**.
- **From the detail screen:** press a saved slot, then with **[Send]** highlighted press the
  encoder (or the Transmit button). The screen shows `TRANSMITTING...` and then returns.

Aim the IR LED at the device. If a device ignores a command, try again closer, or see the notes
in the README about repeats.

### Slots

There are five IR slots. When all five are full, the next recording replaces the oldest. A slot
shows its protocol name, for example `Slot 2: NEC`. IR recordings are kept in RAM only, so they are
lost on reboot.

### IR messages

| Message | Meaning |
|---|---|
| `Signal too long` | The remote's signal was longer than the capture buffer. Try another button. |
| `CANNOT SEND / Protocol unsupported` | Nothing to re-encode and no usable timing data. |
| `CANNOT SEND / Slot is empty` | You tried to send an empty slot. |

## 4. RF Tools

```
RF TOOLS
> Frequency Scanner
  Receive / Record
  Saved Signals
  Transmit
  RF Settings
  < Back
```

The list scrolls. Before using RF, confirm your CC1101 module's band and set it up as described in
[WIRING.md](WIRING.md). **Only transmit on frequencies and at power levels permitted where you
are, to equipment you are authorised to test.**

### First-time RF setup

1. Go to **RF Settings > Freq** and choose the band that matches your module (Low, Medium or
   High), then a preset such as 433.92 MHz.
2. Check **TX pwr** (default 0 dBm).
3. Leave the other values at their defaults until you need to change them.

Settings are saved to flash when you finish each edit, so they survive a restart.

### Frequency Scanner

1. Choose **Frequency Scanner**. It sweeps the band you selected in RF Settings.
2. The screen shows the current frequency and RSSI, a live strength bar, sweep progress, and the
   **peak** (strongest frequency found so far).
3. Trigger a transmitter (for example press a 433 MHz remote) and watch the bar and the peak.
4. **Press** to stop. Rotate to **[Use]** or **[Back]** and press.
   - **Use** sets the peak frequency as your working frequency.
5. The **Receive button** restarts the scan and clears the peak.

The scanner measures signal energy only. `Activity: not decoded` means something was transmitting
there. It does not mean the signal could be received or understood.

### Receive / Record

1. Choose **Receive / Record**, then:
   - **Packet Mode** to receive digital packets that match the configured radio settings, or
   - **Raw OOK Mode** to capture the pulse timings of a simple on/off-keyed remote.
2. The screen shows `RF RECEIVER` and the frequency. Trigger the transmitter.
3. On a capture the screen shows the frequency, modulation, length (or pulse count) and RSSI.
4. Rotate to **Save** or **Retry** and press. Saving opens **Saved Signals** with the cursor on the
   new recording.

Your last choice of mode is remembered, so the **Receive button** in RF Tools starts that mode
straight away.

Notes:
- Packet Mode only hears transmitters that use compatible settings (sync word, data rate,
  modulation). Many remotes will not.
- Raw OOK is for simple fixed-code remotes. Rolling-code remotes (car keys, many garage doors)
  cannot be replayed.
- Weak or noisy captures are rejected. Move the transmitter closer, or check the antenna.

### Saved Signals

Shows the five RF slots, for example `Slot 1: 433.9 PKT` or `Slot 2: 315.0 OOK`. Press a slot to
see its details (frequency, modulation, length or pulses, RSSI, recording number) and **[Send]**
or **[Back]**. An empty slot says `No signal saved`.

### Transmit

- Press a slot in the **Transmit** list to send it straight away, or highlight it and press the
  **Transmit button**.
- **Test beacon** sends a small framed test packet. It is the easiest thing to try first, with a
  second compatible radio in Packet Mode.
- The recording's own frequency and modulation are restored for the send.

If sending is not allowed you will see `TX BLOCKED` and the reason:

| Message | What to do |
|---|---|
| `Band TX disabled` | That band is not enabled for transmitting in `src/config.h`. |
| `Outside TX window` | The frequency is outside the permitted window in `src/config.h`. |
| `Power above limit` | The power is above `RF_TX_POWER_MAX_DBM`. |
| `CC1101 not found` | Check the module's wiring and 3.3 V power. |

Changing the limits in `src/config.h` is your responsibility. Check your local regulations first.

### RF Settings

| Setting | How to change it |
|---|---|
| **Freq** | Opens `RF FREQUENCY`: pick Low, Medium or High, then a preset or **Adjust frequency**. In the editor the encoder changes the value (spin fast for bigger steps). Press to finish. |
| **Mod** | Rotate between `2-FSK` and `OOK`. Press to finish. |
| **Rate** | Rotate through the data rates. Press to finish. |
| **RX BW** | Rotate through the receiver bandwidths. Press to finish. |
| **TX pwr** | Rotate through the allowed powers (up to the configured limit). Press to finish. |

Raw OOK Mode always uses OOK regardless of the Mod setting.

### RF slots

There are five RF slots, separate from the IR ones. When all five are full, the next recording
replaces the oldest RF one. RF recordings are kept in RAM only, so they are lost on reboot.

## 5. Quick reference

| Where | Encoder press | Receive button | Transmit button |
|---|---|---|---|
| Main menu | Enter the mode | Start receiving in that mode | Nothing |
| IR slot list | Open slot / New Recording | Start IR recording | Send the highlighted slot |
| RF Tools | Run the item | Start RF receive | Opens the Transmit list |
| Saved Signals | Open slot | Nothing | Send the highlighted slot |
| Transmit list | Send the slot | Nothing | Send the highlighted slot |
| Signal detail | Send or Back | Nothing | Send |
| Receiving | Cancel | Nothing | Nothing |
| Capture result | Save or Retry | Retry | Nothing |
| Scanner running | Stop | Restart | Nothing |
| Scan stopped | Use or Back | Restart | Nothing |
| Editor | Done | Nothing | Nothing |

## 6. Troubleshooting

| Problem | Try |
|---|---|
| OLED stays blank | Check SDA/SCL and 3.3 V. The serial log prints `[oled]` messages. |
| Encoder goes the wrong way | Set `ENCODER_REVERSE = true` in `src/config.h`. |
| IR signal not detected | Check the receiver's pinout and power, point the remote straight at it. |
| IR device ignores a replay | Check the LED circuit (transistor, resistor, polarity). A phone's front camera shows the LED flashing. |
| `CC1101 not found` | Check 3.3 V, CSN (GPIO17), MISO (GPIO19), and that the module's pins match its labels. |
| Scanner shows only noise | Check the antenna and that the selected band matches your module. |
| Nothing received in Packet Mode | The transmitter probably uses different radio settings. Try Raw OOK, or match the settings in RF Settings. |
| Upload fails | Hold BOOT, tap EN, keep holding BOOT during upload. See the README. |

The serial monitor (`pio device monitor`) prints detailed information for every step, tagged
`[ir]`, `[tx]`, `[rf]`, `[scan]`, `[cfg]`, `[ui]` and `[ctrl]`. It is the first place to look when
something does not behave as expected.

## 7. Limits

- Recordings (IR and RF) are not saved across reboots. RF settings are.
- It does not decode arbitrary RF protocols and cannot replay rolling-code or encrypted remotes.
- Raw OOK replay covers simple fixed-code transmitters only.
- Your module works best in the one band it was built for.
