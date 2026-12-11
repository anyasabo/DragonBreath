// The documents of api/fixtures/ (C2 host program, D17): one copy, in the repo root. The list
// of names is here, and src/mocks/handlers.test.ts checks it against the directory.
// The fixture test of B2 checks each document against its schema, so the casts are safe.
import type { Schemas } from '../api/client';
import autoArmed from '../../../api/fixtures/state/auto_armed.json' with { type: 'json' };
import autoHeating from '../../../api/fixtures/state/auto_heating.json' with { type: 'json' };
import autoHolding from '../../../api/fixtures/state/auto_holding.json' with { type: 'json' };
import dry from '../../../api/fixtures/state/dry.json' with { type: 'json' };
import fanOnly from '../../../api/fixtures/state/fan_only.json' with { type: 'json' };
import fault from '../../../api/fixtures/state/fault.json' with { type: 'json' };
import inhibited from '../../../api/fixtures/state/inhibited.json' with { type: 'json' };
import manual from '../../../api/fixtures/state/manual.json' with { type: 'json' };
import manualOverAuto from '../../../api/fixtures/state/manual_over_auto.json' with { type: 'json' };
import off from '../../../api/fixtures/state/off.json' with { type: 'json' };
import offKlipper from '../../../api/fixtures/state/off_klipper.json' with { type: 'json' };
import offKlipperHelper from '../../../api/fixtures/state/off_klipper_helper.json' with { type: 'json' };
import restarted from '../../../api/fixtures/state/restarted.json' with { type: 'json' };
import firstHeatWrongRoles from '../../../api/fixtures/state/first_heat_wrong_roles.json' with { type: 'json' };
import offPrinting from '../../../api/fixtures/state/off_printing.json' with { type: 'json' };
import setupAp from '../../../api/fixtures/state/setup_ap.json' with { type: 'json' };
import infoSetupAp from '../../../api/fixtures/info/setup_ap.json' with { type: 'json' };
import infoStation from '../../../api/fixtures/info/station.json' with { type: 'json' };
import settings from '../../../api/fixtures/settings/default.json' with { type: 'json' };
import zones from '../../../api/fixtures/zones/default.json' with { type: 'json' };
import logs from '../../../api/fixtures/logs/clock_set.json' with { type: 'json' };

const states = {
	auto_armed: autoArmed,
	auto_heating: autoHeating,
	auto_holding: autoHolding,
	dry,
	fan_only: fanOnly,
	fault,
	inhibited,
	manual,
	manual_over_auto: manualOverAuto,
	off,
	off_klipper: offKlipper,
	off_klipper_helper: offKlipperHelper,
	off_printing: offPrinting,
	restarted: restarted,
	first_heat_wrong_roles: firstHeatWrongRoles,
	setup_ap: setupAp
};

export type StateFixture = keyof typeof states;
export const STATES = states as Record<StateFixture, Schemas['State']>;

export const INFOS = {
	setup_ap: infoSetupAp,
	station: infoStation
} as Record<'setup_ap' | 'station', Schemas['Info']>;

export const SETTINGS = settings as Schemas['Settings'];
export const ZONES = zones as Schemas['Zones'];
export const LOGS = logs as Schemas['Logs'];
