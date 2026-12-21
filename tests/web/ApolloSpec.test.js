import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { describe, expect, it } from 'vitest';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, '../..');
const webRoot = path.join(repoRoot, 'src_assets/common/assets/web');

describe('Apollo Next WebUI Specification Invariants', () => {
  it('contains zero paid VirtualHID or Featured.vue references across active web sources', () => {
    expect(fs.existsSync(path.join(webRoot, 'Featured.vue'))).toBe(false);

    const filesToCheck = [
      'Home.vue',
      'Navbar.vue',
      'Troubleshooting.vue',
      'Pin.vue',
      'Apps.vue',
      'router.js',
      'configs/config_tabs.json',
      'configs/tabs/Inputs.vue',
      'configs/tabs/General.vue',
      'configs/tabs/AudioVideo.vue',
    ];

    for (const rel of filesToCheck) {
      const content = fs.readFileSync(path.join(webRoot, rel), 'utf8');
      expect(content, `${rel} must not reference virtualhid`).not.toMatch(/virtualhid/i);
      expect(content, `${rel} must not reference Featured`).not.toMatch(/Featured/);
      expect(content, `${rel} must not call /api/virtual-input/license`).not.toContain('/api/virtual-input/license');
    }
  });

  it('defines exact Apollo config options in config_tabs.json and en.json without paid keys', () => {
    const tabs = JSON.parse(fs.readFileSync(path.join(webRoot, 'configs/config_tabs.json'), 'utf8'));
    const enLocale = JSON.parse(fs.readFileSync(path.join(webRoot, 'public/assets/locale/en.json'), 'utf8'));

    const allOptions = new Map();
    for (const tab of tabs) {
      for (const [key, val] of Object.entries(tab.options)) {
        allOptions.set(key, { tab: tab.id, val });
      }
    }

    // Paid VirtualHID keys must be absent
    expect(allOptions.has('gamepad_driver')).toBe(false);
    expect(allOptions.has('virtualhid_randomize_mac')).toBe(false);

    // Required Apollo Next free options must exist with exact spec defaults
    expect(allOptions.get('enable_pairing')).toEqual({ tab: 'general', val: 'enabled' });
    expect(allOptions.get('headless_mode')).toEqual({ tab: 'av', val: 'disabled' });
    expect(allOptions.get('double_refreshrate')).toEqual({ tab: 'av', val: 'disabled' });
    expect(allOptions.get('isolated_virtual_display_option')).toEqual({ tab: 'av', val: 'disabled' });
    expect(allOptions.get('fallback_mode')).toEqual({ tab: 'av', val: '1920x1080x60' });

    for (const key of ['enable_pairing', 'headless_mode', 'double_refreshrate', 'isolated_virtual_display_option', 'fallback_mode']) {
      expect(enLocale.config[key], `en.json missing config.${key}`).toBeTruthy();
    }
  });

  it('uses exact Apollo PERM wire bit constants in Troubleshooting.vue', () => {
    const content = fs.readFileSync(path.join(webRoot, 'Troubleshooting.vue'), 'utf8');
    expect(content).toContain('/api/clients/update');
    // Verify wire-level bit values or expressions for PERM groups are present
    expect(content).toMatch(/0x0?100|1\s*<<\s*8|256/);
    expect(content).toMatch(/0x0?1000000|1\s*<<\s*24|16777216/);
  });

  it('exposes OTP generation endpoint in Pin.vue', () => {
    const content = fs.readFileSync(path.join(webRoot, 'Pin.vue'), 'utf8');
    expect(content).toContain('/api/otp');
  });
});
