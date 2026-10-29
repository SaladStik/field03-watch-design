# FIELD / 03 — OLED watch

Current design review: **78 × 50 × 18 mm case**, white-on-black OLED, four buttons and a 22 mm cloth wrap strap. Dimensions exclude the button projections, strap guides and fabric. These images come from the actual Fusion assembly.

The display is the **Waveshare 13992 1.5-inch SSD1327 OLED**, 128 × 128 with 16 gray levels. Its official STEP model replaces the earlier TFT. The rear connector must be desoldered for the proposed thin assembly; seven wires attach to existing board pads. No custom PCB is planned.

## Class proposal and build status

- [Updated class proposal with OLED renders (PDF)](docs/FIELD03-OLED-Class-Proposal.pdf) — Hayden Davac and Nicholas Irvine.
- [Current selected parts, modeled hardware and unfinished work](docs/current-build-status.txt).
- [OLED mechanical and wiring changes](docs/oled-conversion.txt).
- [Native clearance review and its limits](docs/oled-clearance-review.json).

**This remains a prototype design, not a manufacturing release.** The exact Chameleon Ultra SE3 geometry and wired USB power/service arrangement are unresolved. Battery connector fit, remaining wiring, solder allowance and physical testing are still required. The RF allocation is hidden rather than shown as a real device. The Fusion document remains unsaved as requested.

## Exterior

| Front | Top |
| --- | --- |
| ![White OLED watch](images/oled/01-front.png) | ![Top view](images/oled/02-top.png) |

| Rear | USB-C and Power |
| --- | --- |
| ![Rear cover](images/oled/03-back.png) | ![USB-C edge](images/oled/04-usbc.png) |

| Up, OK, Down | microSD edge |
| --- | --- |
| ![Three right buttons](images/oled/05-buttons.png) | ![Card access](images/oled/06-microsd.png) |

| IR optics | Port perspective |
| --- | --- |
| ![IR edge](images/oled/07-ir-edge.png) | ![Port perspective](images/oled/08-ports.png) |

![Continuous cloth wrap](images/oled/17-cloth-wrap.png)

## Internal assembly

The model now includes six microSD wire routes, seven OLED routes, the OLED chip-select pullup and two local jumpers, the discrete buzzer driver and local jumpers, SD pullups and decouplers, battery-sense components and insulation. Colored wires identify nets; the purchase plan does not imply a separate spool of every color. Shared SD/OLED pad junctions are nominal solder-junction geometry. Remaining external branches and service slack are not complete.

| Lid removed | OLED removed for inspection |
| --- | --- |
| ![Installed OLED and electronics](images/oled/09-internals.png) | ![Wiring under the OLED](images/oled/10-under-display.png) |

| Discrete buzzer driver | SD supporting circuit |
| --- | --- |
| ![Buzzer driver](images/oled/11-driver.png) | ![SD pullups and decoupling](images/oled/12-sd-circuit.png) |

| Button mechanisms | Battery seating |
| --- | --- |
| ![Plungers, switches and keepers](images/oled/13-controls.png) | ![Protected 500 mAh pouch](images/oled/14-battery.png) |

## Exploded assembly

The exploded views move existing parts without changing their scale. The cloth strap is shown separately. Only the current lid and OLED are included; superseded components and unverified allocation boxes remain hidden.

| Front | Rear |
| --- | --- |
| ![Exploded front](images/oled/15-exploded-front.png) | ![Exploded rear](images/oled/16-exploded-rear.png) |

![Modeled parts inventory](images/oled/18-parts-layout.png)

Manufacturer geometry is used where available. Switches, small passive packages, printed parts and some socket details are reconstructed or estimated as identified in the build notes. Display graphics are illustrative, not running firmware. The class project will run its application logic as emulated MIPS, with native C/C++ providing the ESP32 hardware services.
