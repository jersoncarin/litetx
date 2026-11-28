import { PageId } from './types';

export type GroupId = 'channels' | 'model' | 'switches' | 'elrs' | 'telemetry' | 'system';

export interface NavGroup {
  id: GroupId;
  label: string; // top menu
  items: { id: PageId; label: string }[]; // side menu (hidden when there is only one)
}

export const NAV_GROUPS: NavGroup[] = [
  {
    id: 'channels',
    label: 'Channels',
    items: [{ id: 'channels', label: 'Channel Monitor' }],
  },
  {
    id: 'model',
    label: 'Model',
    items: [
      { id: 'models', label: 'Models' },
      { id: 'inputs', label: 'Inputs' },
      { id: 'mixer', label: 'Mixes' },
      { id: 'wingmix', label: 'Delta / V-Tail' },
      { id: 'outputs', label: 'Outputs' },
      { id: 'curves', label: 'Curves' },
      { id: 'warnings', label: 'Startup Warnings' },
    ],
  },
  {
    id: 'switches',
    label: 'Switches',
    items: [
      { id: 'switches', label: 'Physical Switches' },
      { id: 'logical', label: 'Logical Switches' },
      { id: 'specialfn', label: 'Special Functions' },
      { id: 'buttons', label: 'Buttons & LEDs' },
    ],
  },
  {
    id: 'elrs',
    label: 'RF Settings',
    items: [
      { id: 'elrs', label: 'RF Module' },
      { id: 'finder', label: 'ELRS Finder' },
    ],
  },
  {
    id: 'telemetry',
    label: 'Telemetry',
    items: [{ id: 'telemetry', label: 'ELRS Telemetry' }],
  },
  {
    id: 'system',
    label: 'System',
    items: [
      { id: 'sound', label: 'Sound' },
      { id: 'calibration', label: 'Sticks & Calibration' },
      { id: 'alarms', label: 'Alarms' },
      { id: 'tools', label: 'Backup & DFU' },
      { id: 'log', label: 'MSP Logs' },
    ],
  },
];

export function groupOf(page: PageId): NavGroup {
  return NAV_GROUPS.find((g) => g.items.some((i) => i.id === page)) ?? NAV_GROUPS[0];
}
