# Home Assistant MQTT Discovery · CC2 Control 1.2.43

Development build for the CC2 and CC2L on Community 4.5 Stable B. No signed installer is included here. Do not copy the development executable onto a printer.

## What the setting does

In **Settings → Integrations → Home Assistant · MQTT Discovery** the default is **Off**. Enabling or disabling requires the existing LAN access code. The printer publishes machine status, progress in percent, nozzle temperature and bed temperature. It accepts no commands from MQTT. No file names, serial numbers, job IDs, access codes or images are included in these topics.

The first version uses the broker already configured in Home Assistant. Enable MQTT discovery there with the default discovery prefix and birth message. The printer does not start a broker. The broker and the Home Assistant server can be on different hosts. [Home Assistant MQTT setup and discovery](https://www.home-assistant.io/integrations/mqtt/#device-discovery-payload)

## Connection profiles

**TLS** is selected first. The web panel on port 8081 never asks for the broker password. An administrator provisions the following two files separately through an authenticated, encrypted channel. The parent directory `/opt/usr/cc2-home-assistant` must belong to the service account and have mode `0700`. Use regular files owned by that account with mode `0600` and no links. The account on Stable B is normally root. The panel writes its own `settings.json` there and keeps the device ID when the feature is turned off. Never copy this identity to another printer.

- `ca.pem` contains only the public CA certificate(s) for the MQTT server, in PEM format, at most 8 KiB. Never install a CA private key.
- `broker.json` contains the private address, certificate name and dedicated broker credentials. It must be smaller than 1 KiB. Use a private IPv4 address, a port between 1024 and 65535, a certificate DNS name, an ASCII username up to 64 characters and an ASCII password up to 128 characters. The address and server name are independent to avoid DNS lookups during printing.

Example with dummy values

```json
{
  "ip": "192.168.10.11",
  "port": 8883,
  "server": "mqtt.home.example",
  "username": "cc2_telemetry",
  "password": "REPLACE_WITH_A_DEDICATED_BROKER_PASSWORD"
}
```

This file contains a readable secret. Do not paste it in reports, issues or screenshots. Use a different account from Home Assistant's administrative account and the printer's LAN credentials. TLS requires a valid clock and a certificate matching the configured server name. Failure never selects the anonymous connection. Disable first when changing a profile, then enable again.

**Anonymous LAN** uses a private IPv4 address at TCP port 1883 and publishes unencrypted telemetry without a username or password. Select it only for a trusted, isolated network where a broker is already configured for this purpose. Do not change the main broker's authentication policy to accommodate it. The separate ELEGOO connection on the printer remains untouched.

## MQTT behavior and permissions

The stable random device ID is 23 characters long and starts with `cc2`. Use that value for `<id>` below. An administrator can read it from the local settings file after the first activation. Only that ID is needed to restrict the ACL. The client ID equals the device ID.

| Direction | Topic | Behavior |
|---|---|---|
| Publish | `homeassistant/device/<id>/config` | Four sensor definitions in one device discovery document |
| Publish | `cc2control/<id>/state` | One JSON snapshot with status, progress, nozzle and bed |
| Publish | `cc2control/<id>/availability` | Retained online/offline, offline Last Will |
| Subscribe | `homeassistant/status` | Only an exact `online` payload requests a fresh announcement |

Discovery is sent on connection and on Home Assistant birth. Leave the birth message enabled because discovery is not retained. The snapshot is sent at most once per 5 seconds during normal operation and refreshed every 30 seconds when online. Print telemetry older than the local timeout makes the device unavailable. DNS, remote polling and inbound control topics are not required. Reconnection waits grow from 5 to 120 seconds. [MQTT 3.1.1 specification](https://docs.oasis-open.org/mqtt/mqtt/v3.1.1/os/mqtt-v3.1.1-os.html)

Disabling while connected requests removal of the discovery entry and marks the device offline. If the broker cannot receive the removal message, an unavailable entry may remain in Home Assistant. No cleanup worker runs after shutdown. The saved profile is preserved. If the broker is unreachable during removal, delete the stale device entry in Home Assistant after confirming the ID.

## Resource boundaries

With the feature off there is no HA thread, TLS context, periodic broker job or network socket. A small choice record remains. Opening Integrations performs one read of the panel status. With the feature on, one worker has a 128 KiB stack limit, a single 192-byte state payload, a 2048-byte outgoing packet buffer and a 192-byte input buffer. TLS uses additional memory, including buffers allocated by Mbed TLS. These are engineering limits, not an estimate of resident memory on a printer. No queue of missed events is stored. The main thread does not wait on broker I/O.

The default build links the pinned Mbed TLS sources in the panel. Keep the two Stable B update profiles and their individual verifier pins. Validate package size, model checks, real Home Assistant discovery, loss of a broker during a print and memory under load before release.
