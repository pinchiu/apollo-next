import { mount, flushPromises } from '@vue/test-utils'
import { afterEach, describe, expect, it, vi } from 'vitest'

vi.mock('../../src_assets/common/assets/web/Navbar.vue', () => ({
  default: { template: '<div />' },
}))
vi.mock('../../src_assets/common/assets/web/ResourceCard.vue', () => ({
  default: { template: '<div />' },
}))

import Home from '../../src_assets/common/assets/web/Home.vue'

async function mountHome(platform, {
  controller,
  notifyPreReleases,
  vigembus = {
    installed: false,
    version: '',
    version_compatible: false,
    supported_versions: '>= 1.0.0',
  },
  permissions = [],
} = {}) {
  vi.stubGlobal('fetch', vi.fn(async url => {
    if (url === './api/config') {
      return { json: async () => ({ platform, controller, notify_pre_releases: notifyPreReleases, version: '2026.927.1200' }) }
    }
    if (url === './api/virtual-input/status') {
      return { json: async () => ({ vigembus }) }
    }
    if (url === './api/permissions') {
      return { json: async () => ({ permissions }) }
    }
    if (url === './api/logs') {
      return { text: async () => '' }
    }
    if (url === 'https://api.github.com/repos/SunshineStream/Sunshine/releases/latest') {
      return { json: async () => ({ tag_name: 'v2026.927.1200' }) }
    }
    if (url === 'https://api.github.com/repos/SunshineStream/Sunshine/releases') {
      return { json: async () => [{ tag_name: 'v2026.927.1200', prerelease: true }] }
    }
    throw new Error(`Unexpected fetch: ${url}`)
  }))

  const wrapper = mount(Home, {
    global: {
      mocks: { $t: key => key },
      stubs: { RouterLink: true },
    },
  })
  await flushPromises()
  return wrapper
}

afterEach(() => {
  vi.unstubAllGlobals()
})

describe('home page', () => {
  it('links to permission controls when macOS is missing required access', async () => {
    const wrapper = await mountHome('macos', { permissions: [
      { id: 'screen_recording', status: 'denied', required: true, verifiable: true },
      { id: 'notifications', status: 'denied', required: false, verifiable: true },
      { id: 'local_network', status: 'on_use', required: true, verifiable: false },
    ] })
    expect(wrapper.text()).toContain('index.permissions_missing_title')
    expect(wrapper.findAll('.alert-warning a, .alert-warning router-link-stub').length).toBeGreaterThan(0)
    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/status')
    wrapper.unmount()
  })

  it('links to permission guidance when Windows cannot access its config directory', async () => {
    const wrapper = await mountHome('windows', {
      vigembus: { installed: true, version: '1.22.0', version_compatible: true, supported_versions: '>= 1.0.0' },
      permissions: [
        { id: 'config_directory', status: 'denied', required: true, verifiable: true },
      ],
    })
    expect(wrapper.text()).toContain('index.permissions_missing_title')
    wrapper.unmount()
  })

  it.each([['disabled', false], ['enabled', true]])('interprets %s pre-release notifications', async (setting, expected) => {
    const wrapper = await mountHome('windows', {
      notifyPreReleases: setting,
      vigembus: { installed: true, version: '1.22.0', version_compatible: true, supported_versions: '>= 1.0.0' },
    })
    expect(wrapper.vm.notifyPreReleases).toBe(expected)
    wrapper.unmount()
  })

  it.each([undefined, 'enabled', 'yes', '1'])('shows the ViGEmBus warning on Windows with controller set to %s', async controller => {
    const wrapper = await mountHome('windows', { controller })

    expect(fetch).toHaveBeenCalledWith('./api/virtual-input/status')
    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/license')
    const notice = wrapper.get('.alert.alert-warning.my-4')
    expect(notice.text()).toContain('index.vigembus_required_title')
    expect(notice.text()).toContain('index.vigembus_not_installed_desc')
    expect(wrapper.vm.vigembusNotice.to).toBe('/troubleshooting#virtual-gamepad')
    wrapper.unmount()
  })

  it('warns Windows users when the installed ViGEmBus version is unsupported', async () => {
    const wrapper = await mountHome('windows', {
      vigembus: {
        installed: true,
        version: '1.0.0',
        version_compatible: false,
        supported_versions: '>= 1.22.0',
      },
    })

    const notice = wrapper.get('.alert.alert-warning.my-4')
    expect(notice.text()).toContain('index.vigembus_required_title')
    expect(notice.text()).toContain('index.vigembus_outdated_desc')
    expect(wrapper.vm.vigembusNotice.params).toEqual({
      version: '1.0.0',
      supported_versions: '>= 1.22.0',
    })
    wrapper.unmount()
  })

  it('does not warn when ViGEmBus is installed and compatible', async () => {
    const wrapper = await mountHome('windows', {
      vigembus: { installed: true, version: '1.22.0', version_compatible: true, supported_versions: '>= 1.0.0' },
    })

    expect(fetch).toHaveBeenCalledWith('./api/virtual-input/status')
    expect(wrapper.find('.alert.alert-warning.my-4').exists()).toBe(false)
    wrapper.unmount()
  })

  it.each(['disabled', 'disable', 'false', 'no', 'OFF', '0', false, 0])('skips driver checks with controller set to %j', async controller => {
    const wrapper = await mountHome('windows', { controller })

    expect(wrapper.find('.alert.alert-warning.my-4').exists()).toBe(false)
    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/status')
    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/license')
    expect(fetch).toHaveBeenCalledWith('./api/logs')
    wrapper.unmount()
  })

  it.each(['macos', 'linux'])('does not query Windows driver status or show a notice on %s', async platform => {
    const wrapper = await mountHome(platform)

    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/status')
    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/license')
    expect(wrapper.find('.alert.alert-warning.my-4').exists()).toBe(false)
    wrapper.unmount()
  })
})
