# Moto Gauge - Android companion app

Plain Kotlin, no third-party libraries. minSdk 33, built against API 35.

## Build & run
1. Android Studio -> Open -> select this folder. Accept any "upgrade Android Gradle Plugin" prompt.
2. Plug in the phone (USB debugging on) and press Run.
3. Open the app and follow the pop-ups, or Menu -> Setup guide.

## Using the app
The home screen shows what the link is doing: gauge connection, current navigation, music and
garage door. The link starts by itself when the app is opened and, once auto-start is allowed,
whenever Android sees the gauge power up.

On first launch the app asks for each thing it needs with a pop-up. Each is asked once; it
is asked again only if it was allowed and has since been turned off. "Not now" is remembered.

Menu (top right):
- **Setup guide** - step-by-step walkthrough: the gauge first, then the garage door (optional).
- **Permissions** - everything the app uses, whether it is on, and a button to turn it on.
- **Garage door** - door name, test buttons, re-learning after a myQ redesign.
- **Debug log** - the log, "Copy debug log", raw data last sent, "Restart gauge link".

If a settings switch is greyed out: App info -> three-dot menu -> "Allow restricted settings".

## Which music app the gauge follows
Whatever is playing now; otherwise the app that played last, if it is still running. A
different app that only has a paused session left in the background is ignored.

If play is pressed on the gauge while the last app isn't running, the app restarts it: with
a "play" media key when Android would deliver that key to the right app (nothing opens), or
else by opening the app and sending play. The log lines start with "resume" or "play with".

## Debug log
Menu -> Debug log -> "Copy debug log". Lines starting with MAPS show every field of the Maps
notification; lines starting with MYQ show what was on the myQ screen.

## Code map
- `MainActivity` home screen and menu - `SetupActivity` guide - `PermissionsActivity` -
  `GarageActivity` - `LogActivity`
- `Perms` the single list of permissions (used by the pop-ups, the screen and the guide)
- `GaugeService` / `GaugeBle` / `GaugeLink` the Bluetooth link - `GaugePresenceService` auto-start
- `GaugeNotificationListener` / `MapsParser` navigation and music
- `GarageAccessibilityService` / `DoorFinder` / `GarageUnlockActivity` garage door

## Garage door (myQ)
myQ has no way in for other apps, so Moto Gauge opens the myQ app and taps the door for you.
The gauge's Garage screen sends the request (push the knob twice); progress shows on the gauge.

Setup: follow Menu -> Setup guide (steps 9 to 13). In short: sign in to myQ, enter the door's
name, turn on Garage door control (Accessibility), and add "MotoGauge" as a trusted device
under Extend Unlock so the locked phone can act. Without the trusted device a request ends
with "Phone locked".

Menu -> Garage door has the test buttons: a dry run that presses nothing, and a real press.
If something fails, copy the debug log: the MYQ lines list what was on the myQ screen.

### If myQ is redesigned
The door button is found three ways, in order (`DoorFinder.kt`):
1. myQ's known layout (October 2026).
2. A button learned earlier.
3. A guess: the label that reads exactly your door's name and has an open/closed status
   beside it, then the most door-like tappable thing next to it.

After every press the app watches the door's status text. A guess that makes it change
("Closed" -> "Opening") is saved as the learned button and used from then on, so a redesign
normally fixes itself on the first use: the gauge shows "Trying a button", then "Learned button".

If the gauge shows "No change seen", the guess was wrong and nothing was saved. Use
"Try the next button candidate" under Menu -> Garage door (door in view) until it reports
"Learned button". "Forget the learned button" starts over. It cannot learn if myQ stops
showing an open/closed status next to the door's name; send the debug log in that case.

Limits: Extend Unlock only keeps an already-unlocked phone unlocked, for up to 4 hours.
A myQ update can move the button; see "If myQ is redesigned".
