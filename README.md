# FIELD / 03 — Watch design preview

A wider, lower watch concept with a **78 × 50 × 18 mm rigid case** and a **22 mm cloth wrap strap**. Case dimensions exclude button projections, strap guides and fabric. The gallery uses screenshots of the Fusion CAD assembly.

## Proposal and build notes

[Read the class project proposal (PDF)](docs/MIPS_Flipper_Smartwatch_Proposal_Updated.pdf) by Hayden Davac and Nicholas Irvine. It follows the CPSC 3615 sample structure: objective, motivation, goals, key concepts, implementation approach, assessment focus, deliverables, timeline, and conclusion, illustrated with the current CAD renders. The planned Chameleon Ultra SE3 remains unverified for fit and BLE integration.

- [Battery, onboard charging and latest pin map](docs/battery-and-charging.txt)
- [Buzzer driver and wiring notes](docs/buzzer-wiring.txt)
- [CAD clearance check results](docs/cad-clearance-checks.json)

These are proposed circuits and mechanical checks; the assembled electronics have not been bench-tested.

## Exterior

| Front perspective | Top |
| --- | --- |
| ![Front perspective](images/01-front.png) | ![Top view](images/02-top.png) |

| Back | Left — USB-C |
| --- | --- |
| ![Back view](images/03-back.png) | ![Left side with USB-C](images/04-left-usbc.png) |

| Right — buttons | microSD edge |
| --- | --- |
| ![Right side controls](images/05-right-buttons.png) | ![microSD slot edge](images/06-microsd-edge.png) |

| Bottom edge | Ports perspective |
| --- | --- |
| ![Bottom edge](images/07-bottom-edge.png) | ![USB-C and microSD perspective](images/08-ports-perspective.png) |

![Full-length cloth wrap, top view](images/16-full-cloth-wrap.png)

Full-length view of the cloth wrap strap.

## Inside the case

These views show mechanical placement. The electrical wire harness is not modeled.

| Internal layout | Buzzer detail |
| --- | --- |
| ![Internal assembly](images/09-internals.png) | ![Buzzer placement and grille](images/10-buzzer-detail.png) |

| Battery sensing detail | Battery position |
| --- | --- |
| ![Battery sensing components](images/11-battery-sense-detail.png) | ![Battery position inside the case](images/12-battery-position.png) |

![Button plungers, switches and keepers with the face removed](images/17-controls-detail.png)

Controls with the face removed, showing the plungers, switches and keepers.

## Exploded assembly

| Front | Rear |
| --- | --- |
| ![Exploded assembly from the front](images/13-exploded-front.png) | ![Exploded assembly from the rear](images/14-exploded-rear.png) |

These two exploded views omit only the cloth strap, shown in the parts layout below and the full-length strap view above.

![Separated parts layout](images/15-parts-layout.png)

The parts layout preserves relative size. The full strap is on the left; the centre column holds the bezel, midcase, rear and fasteners from top to bottom. Electronics sit to the right. The far-right control rows are Up, OK, Down and Power, each arranged as plunger, switch and keeper.

## Design status

The assembly combines manufacturer-supplied XIAO, display and battery geometry with reconstructed mechanical details and estimated allowances. Display graphics are illustrative, not live firmware.

The Fusion model is intentionally **unsaved** and is **not a manufacturing release**. Printed tolerances, connectors, solder joints, wiring, retention and wrist comfort still need physical checks. Electrical operation has not been bench-tested. The RF bay is a space allowance; the actual RF device's fit, access and performance remain unverified.
