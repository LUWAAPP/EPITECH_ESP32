"""Extract one ESP32 login from a Learn IoT setup packet, never the whole kit."""
import argparse
from getpass import getpass
import json
from pathlib import Path
import re
from tempfile import TemporaryDirectory


DESTINATION = Path(__file__).resolve().parents[1] / 'src/campus/secrets.local.h'


def settings(packet, group, node):
    mqtt = packet['mqtt']
    device = mqtt['devices'][node]
    if mqtt['host'] != 'learn-iot.unloquer.org' or mqtt['port'] != 8883 or mqtt['tls'] is not True:
        raise ValueError('Expected the Learn IoT MQTT/TLS endpoint on port 8883')
    if (packet['dashboard']['username'] != group or device['username'] != f'{group}-{node}' or
            device['telemetry_topic'] != f'campus/{group}/{node}/telemetry'):
        raise ValueError('The packet, group, device username and telemetry topic do not match')
    if not isinstance(device['password'], str) or not device['password']:
        raise ValueError('Missing device password')
    return {'NODE_ID': node, 'DEVICE_USER': device['username'], 'DEVICE_PASSWORD': device['password'],
            'TELEMETRY_TOPIC': device['telemetry_topic']}


def write_header(values):
    # Only replace the previous config after all prompts and validation succeed.
    lines = ['#pragma once']
    for name, value in values.items():
        if any(ord(c) < 32 for c in value):
            raise ValueError(f'Control characters are not allowed in {name}')
        literal = json.dumps(value, ensure_ascii=False).replace('?', r'\?')
        lines.append(f'static constexpr char {name}[] = {literal};')
    with TemporaryDirectory(dir=DESTINATION.parent) as folder:
        tmp = Path(folder) / DESTINATION.name
        tmp.touch(mode=0o600)
        tmp.write_text('\n'.join(lines) + '\n', encoding='utf-8')
        tmp.replace(DESTINATION)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('packet', type=Path, help='Path to the extracted access.json')
    parser.add_argument('--group', required=True, help='Assigned group, e.g. g05')
    parser.add_argument('--node', default='p01', help='Enrolled physical node (default: p01)')
    args = parser.parse_args()
    if not re.fullmatch(r'g(0[1-9]|1[0-5])', args.group) or not re.fullmatch(r'[a-z][a-z0-9]{1,15}', args.node):
        parser.error('Expected a group g01–g15 and a valid node ID')
    try:
        packet = json.loads(args.packet.read_text(encoding='utf-8'))
        values = settings(packet, args.group, args.node)
        ssid = input('2.4 GHz WiFi SSID: ')
        password = getpass('WiFi password (empty for open networks): ')
        if not 1 <= len(ssid.encode()) <= 32 or len(password.encode()) > 64:
            parser.error('SSID must be 1–32 bytes and password at most 64 bytes')
        write_header(dict(values, WIFI_SSID=ssid, WIFI_PASSWORD=password))
    except (KeyError, TypeError):
        parser.error('Invalid access.json or node not enrolled in this packet')
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(f'Configured {values["DEVICE_USER"]} → {values["TELEMETRY_TOPIC"]}. Build with pio run -e campus.')


if __name__ == '__main__':
    main()
