import { defineConfig } from 'vitepress';

export default defineConfig({
  title: 'LiteTX',
  description: 'Open-source firmware and web configurator for the RadioMaster T8L — Keep it simple!',
  head: [['link', { rel: 'icon', type: 'image/svg+xml', href: '/logo.svg' }]],
  themeConfig: {
    logo: '/logo.svg',
    siteTitle: 'LiteTX',
    search: {
      provider: 'local',
    },
    nav: [
      { text: 'Guide', link: '/guide/flashing' },
      { text: 'Models & Mixer', link: '/guide/models-and-mixer' },
      { text: 'ELRS & Finder', link: '/guide/elrs-and-finder' },
      { text: 'Troubleshooting', link: '/guide/backup-and-system' },
      { text: 'Configurator', link: '/configurator/', target: '_self' },
    ],
    sidebar: [
      {
        text: 'Getting Started',
        items: [
          { text: '1. Flashing LiteTX', link: '/guide/flashing' },
          { text: '2. First Boot & Connecting', link: '/guide/getting-started' },
          { text: '3. Stick & Pot Calibration', link: '/guide/calibration' },
        ],
      },
      {
        text: 'Radio Setup',
        items: [
          { text: '4. Models, Mixes & Outputs', link: '/guide/models-and-mixer' },
          { text: '5. Switches, Buttons & LEDs', link: '/guide/switches-and-buttons' },
          { text: '6. ELRS, Finder & Passthrough', link: '/guide/elrs-and-finder' },
          { text: '7. Backup, Alarms & Help', link: '/guide/backup-and-system' },
        ],
      },
    ],
    socialLinks: [{ icon: 'github', link: 'https://github.com/jersoncarin/litetx' }],
    footer: {
      message:
        'Released under GPL-2.0. Independent open-source project, not affiliated with or endorsed by RadioMaster.',
      copyright: 'Copyright © 2026 Jerson Carin',
    },
  },
});
