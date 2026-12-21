import { mount, flushPromises } from '@vue/test-utils'
import { afterEach, describe, expect, it, vi } from 'vitest'

vi.mock('../../src_assets/common/assets/web/Navbar.vue', () => ({
  default: { template: '<div />' },
}))

import Troubleshooting from '../../src_assets/common/assets/web/Troubleshooting.vue'
import Pin from '../../src_assets/common/assets/web/Pin.vue'
import createSunshineI18n from '../../src_assets/common/assets/web/locale.js'
import en from '../../src_assets/common/assets/web/public/assets/locale/en.json'

/**
 * @brief Mount troubleshooting with mocked API responses and an optional Vue I18n instance.
 *
 * @param {string} platform Host platform.
 * @param {object} options Optional controller setting, ViGEmBus status, permissions, and i18n.
 * @return {Promise<object>} Mounted troubleshooting wrapper.
 */
async function mountTroubleshooting(platform, {
  controller = 'enabled',
  vigembus = {},
  permissions = [],
  clients = [],
  i18n = null,
} = {}) {
  vi.stubGlobal('fetch', vi.fn(async (url) => {
    if (url === './api/config') {
      return { json: async () => ({ platform, controller }) }
    }
    if (url === './api/virtual-input/status') {
      return {
        json: async () => ({
          vigembus: {
            installed: false,
            version: '',
            version_compatible: false,
            minimum_version: '1.22.0',
            supported_versions: '>= 1.22.0',
            ...vigembus,
          },
        }),
      }
    }
    if (url === './api/permissions') {
      return { ok: true, json: async () => ({ permissions }) }
    }
    if (url === './api/permissions/request') {
      return { ok: true, json: async () => ({ status: true }) }
    }
    if (url === './api/logs') {
      return { text: async () => '' }
    }
    if (url === './api/clients/list') {
      return { json: async () => ({ status: true, named_certs: clients }) }
    }
    return {
      ok: true,
      json: async () => ({ status: true }),
    }
  }))

  const wrapper = mount(Troubleshooting, {
    global: {
      mocks: i18n ? {} : { $t: key => key },
      plugins: i18n ? [i18n] : [],
      stubs: { Navbar: true, RouterLink: true },
    },
  })
  await flushPromises()
  return wrapper
}

afterEach(() => {
  vi.unstubAllGlobals()
  vi.restoreAllMocks()
})

describe('troubleshooting page', () => {
  it.each([
    ['valid', false],
    ['malformed', true],
  ])('renders Linux permissions and device management with %s translation messages', async (_description, malformed) => {
    const catalog = structuredClone(en)
    catalog._common.loading = malformed ? 'Loadingchar@@0' : 'Translated loading'
    catalog.troubleshooting.driver_release_checking = malformed ? 'Checkingchar@@0' : 'Translated checking'
    catalog.troubleshooting.permissions_name = malformed ? 'Permissionchar@@0' : 'Translated permission'
    catalog.apps.delete_confirm = 'Delete translated {name}?'
    catalog.troubleshooting.troubleshooting = 'Translated troubleshooting'
    catalog.troubleshooting.unpair_title = 'Translated unpair'
    catalog.troubleshooting.logs = 'Translated logs'

    vi.spyOn(console, 'error').mockImplementation(() => {})
    vi.stubGlobal('fetch', vi.fn(async url => ({
      json: async () => url === './api/configLocale' ? { locale: 'de' } : catalog,
    })))
    const i18n = await createSunshineI18n()
    const wrapper = await mountTroubleshooting('linux', {
      controller: 'none',
      permissions: [{ id: 'input', status: 'granted', required: true }],
      i18n,
    })

    try {
      expect(i18n.global.t('_common.loading')).toBe(malformed ? en._common.loading : catalog._common.loading)
      expect(i18n.global.t('troubleshooting.driver_release_checking')).toBe(
        malformed ? en.troubleshooting.driver_release_checking : catalog.troubleshooting.driver_release_checking
      )
      expect(i18n.global.t('apps.delete_confirm', { name: 'Moonlight' })).toBe(
        catalog.apps.delete_confirm.replace('{name}', 'Moonlight')
      )
      expect(wrapper.get('h1').text()).toBe(catalog.troubleshooting.troubleshooting)
      expect(wrapper.get('.permission-table-shell th').text()).toBe(
        malformed ? en.troubleshooting.permissions_name : catalog.troubleshooting.permissions_name
      )
      expect(wrapper.get('#unpair').text()).toBe(catalog.troubleshooting.unpair_title)
      expect(wrapper.get('#logs').text()).toBe(catalog.troubleshooting.logs)
      expect(wrapper.find('.permission-table-shell tbody tr').exists()).toBe(true)
      expect(wrapper.find('.virtual-gamepad-card').exists()).toBe(false)
    } finally {
      wrapper.unmount()
      i18n.dispose()
    }
  })

  it('orders permission rows consistently across platforms', async () => {
    const permissions = [
      { id: 'local_network', status: 'on_use', required: true },
      { id: 'config_directory', status: 'granted', required: true },
      { id: 'microphone', status: 'granted', required: false },
      { id: 'system_audio', status: 'on_use', required: true },
      { id: 'notifications', status: 'granted', required: false },
      { id: 'input', status: 'granted', required: true },
      { id: 'screen_recording', status: 'granted', required: true },
    ]
    for (const platform of ['macos', 'windows']) {
      const wrapper = await mountTroubleshooting(platform, { controller: 'disabled', permissions })
      expect(wrapper.findAll('.permission-table-shell tbody tr').map(row => row.get('strong').text())).toEqual([
        'troubleshooting.permission_screen_recording',
        'troubleshooting.permission_input',
        'troubleshooting.permission_notifications',
        'troubleshooting.permission_microphone',
        'troubleshooting.permission_system_audio',
        'troubleshooting.permission_local_network',
        'troubleshooting.permission_config_directory',
      ])
      wrapper.unmount()
    }
  })

  it('shows macOS permission status and requests access from the row button', async () => {
    const wrapper = await mountTroubleshooting('macos', {
      permissions: [
        { id: 'screen_recording', status: 'denied', required: true, requestable: true },
        { id: 'notifications', status: 'granted', required: false },
        { id: 'system_audio', status: 'on_use', required: true, requestable: true },
      ],
    })

    expect(wrapper.get('#permissions').text()).toBe('troubleshooting.permissions_title')
    const card = wrapper.findAll('.card').find(item => item.find('#permissions').exists())
    expect(card.findAll('.permission-table-shell tbody tr')).toHaveLength(3)
    expect(card.get('.permission-table-shell thead').text()).toContain('troubleshooting.permissions_requirement')
    expect(card.findAll('.permission-table-shell tbody button')).toHaveLength(2)
    const screenRow = card.findAll('.permission-table-shell tbody tr').find(row => row.text().includes('permission_screen_recording'))
    expect(screenRow.get('.status-icon').classes()).toContain('status-icon-danger')
    expect(screenRow.get('.status-icon svg').exists()).toBe(true)
    expect(screenRow.get('.status-icon .visually-hidden').text()).toBe('troubleshooting.permissions_status_denied')
    expect(screenRow.get('.status-icon').attributes('title')).toBe('troubleshooting.permissions_status_denied')
    expect(screenRow.get('.status-icon').attributes('role')).toBeUndefined()
    expect(screenRow.get('.status-icon').attributes('tabindex')).toBeUndefined()
    const audioRow = card.findAll('.permission-table-shell tbody tr').find(row => row.text().includes('permission_system_audio'))
    expect(audioRow.get('.status-icon').classes()).toContain('status-icon-primary')
    expect(audioRow.get('.status-icon').attributes('title')).toBe('troubleshooting.permissions_status_on_use')
    await screenRow.get('button').trigger('click')
    await flushPromises()
    expect(fetch).toHaveBeenCalledWith('./api/permissions/request', expect.objectContaining({
      method: 'POST',
      body: JSON.stringify({ id: 'screen_recording' }),
    }))
    expect(screenRow.text()).toContain('troubleshooting.permission_screen_recording_help')
    wrapper.unmount()
  })

  it('shows macOS input access recovery steps when the request button is used', async () => {
    const wrapper = await mountTroubleshooting('macos', {
      permissions: [{ id: 'input', status: 'denied', required: true, requestable: true }],
    })

    const row = wrapper.get('.permission-table-shell tbody tr')
    await row.get('button').trigger('click')
    await flushPromises()
    expect(fetch).toHaveBeenCalledWith('./api/permissions/request', expect.objectContaining({
      method: 'POST',
      body: JSON.stringify({ id: 'input' }),
    }))
    expect(row.text()).toContain('troubleshooting.permission_input_help')
    wrapper.unmount()
  })

  it('shows Local Network setup steps after opening Privacy & Security', async () => {
    const wrapper = await mountTroubleshooting('macos', {
      permissions: [{ id: 'local_network', status: 'on_use', required: true, requestable: true }],
    })

    const row = wrapper.get('.permission-table-shell tbody tr')
    expect(row.get('button').text()).toBe('troubleshooting.permissions_privacy_settings')
    await row.get('button').trigger('click')
    await flushPromises()
    expect(fetch).toHaveBeenCalledWith('./api/permissions/request', expect.objectContaining({
      method: 'POST',
      body: JSON.stringify({ id: 'local_network' }),
    }))
    expect(row.text()).toContain('troubleshooting.permission_local_network_help')
    wrapper.unmount()
  })

  it('shows Windows directory access with setup steps', async () => {
    const wrapper = await mountTroubleshooting('windows', {
      controller: 'disabled',
      permissions: [
        { id: 'config_directory', status: 'denied', required: true, verifiable: true, requestable: false },
      ],
    })
    expect(wrapper.find('#permissions').exists()).toBe(true)
    const row = wrapper.get('.permission-table-shell tbody tr')
    await row.get('button').trigger('click')
    expect(row.find('output').exists()).toBe(true)
    expect(row.text()).toContain('troubleshooting.permission_config_directory_help')
    expect(fetch).not.toHaveBeenCalledWith('./api/permissions/request', expect.anything())
    wrapper.unmount()
  })

  it('shows Linux input setup steps', async () => {
    const wrapper = await mountTroubleshooting('linux', {
      controller: 'none',
      permissions: [
        { id: 'input', status: 'denied', required: true, verifiable: true, requestable: false },
      ],
    })
    await wrapper.get('.permission-table-shell tbody button').trigger('click')
    expect(wrapper.text()).toContain('troubleshooting.permission_input_help_linux')
    wrapper.unmount()
  })

  it('shows distinct icons for granted, unrequested, and unknown permissions', async () => {
    const wrapper = await mountTroubleshooting('macos', {
      permissions: [
        { id: 'notifications', status: 'granted', required: false },
        { id: 'microphone', status: 'not_determined', required: false, requestable: true },
        { id: 'input', status: 'unknown', required: true },
      ],
    })

    const icons = wrapper.findAll('.permission-table-shell tbody .status-icon')
    expect(icons.every(icon => icon.find('svg').exists())).toBe(true)
    expect(icons.map(icon => icon.classes().find(name => name.startsWith('status-icon-')))).toEqual([
      'status-icon-warning', 'status-icon-success', 'status-icon-neutral',
    ])
    expect(icons.map(icon => icon.attributes('title'))).toEqual([
      'troubleshooting.permissions_status_unknown',
      'troubleshooting.permissions_status_granted',
      'troubleshooting.permissions_status_not_determined',
    ])
    expect(wrapper.findAll('.permission-table-shell tbody button')).toHaveLength(2)
    wrapper.unmount()
  })
})

describe('ViGEmBus troubleshooting', () => {
  it('shows the ViGEmBus driver row on Windows and refreshes its status', async () => {
    const wrapper = await mountTroubleshooting('windows', {
      vigembus: {
        installed: true,
        version: '1.22.0',
        version_compatible: true,
        supported_versions: '>= 1.22.0',
      },
    })

    expect(wrapper.get('#virtual-gamepad').text()).toBe('troubleshooting.virtual_gamepad')
    expect(wrapper.find('.virtual-gamepad-section').exists()).toBe(true)
    expect(wrapper.findAll('.driver-table-shell tbody tr')).toHaveLength(1)
    expect(wrapper.find('#vigembus').exists()).toBe(true)
    expect(wrapper.find('.driver-table-shell').text()).toContain('1.22.0')
    expect(wrapper.find('.driver-table-shell').text()).toContain('>= 1.22.0')
    expect(wrapper.find('#vigembus a').attributes('href')).toBe('https://github.com/nefarius/ViGEmBus/releases/latest')
    const status = wrapper.get('#vigembus .driver-status-icon')
    expect(status.classes()).toContain('status-icon-success')
    expect(status.get('svg').exists()).toBe(true)
    expect(status.get('.visually-hidden').text()).toBe('troubleshooting.driver_status_compatible')
    expect(status.attributes('title')).toBe('troubleshooting.driver_status_compatible')
    expect(status.attributes('role')).toBeUndefined()
    expect(status.attributes('tabindex')).toBeUndefined()
    expect(fetch).toHaveBeenCalledWith('./api/virtual-input/status')
    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/license')

    await wrapper.get('.driver-refresh-button').trigger('click')
    await flushPromises()
    expect(fetch.mock.calls.filter(([url]) => url === './api/virtual-input/status')).toHaveLength(2)
    wrapper.unmount()
  })

  it('shows ViGEmBus as not installed when the driver is missing', async () => {
    const wrapper = await mountTroubleshooting('windows')

    const status = wrapper.get('#vigembus .driver-status-icon')
    expect(status.classes()).toContain('status-icon-neutral')
    expect(status.attributes('title')).toBe('troubleshooting.driver_status_not_installed')
    expect(status.get('.visually-hidden').text()).toBe('troubleshooting.driver_status_not_installed')
    expect(wrapper.get('#vigembus').text()).toContain('troubleshooting.driver_not_installed')
    wrapper.unmount()
  })

  it('shows ViGEmBus as unsupported when the installed version is incompatible', async () => {
    const wrapper = await mountTroubleshooting('windows', {
      vigembus: {
        installed: true,
        version: '1.0.0',
        version_compatible: false,
      },
    })

    const status = wrapper.get('#vigembus .driver-status-icon')
    expect(status.classes()).toContain('status-icon-danger')
    expect(status.attributes('title')).toBe('troubleshooting.driver_status_unsupported')
    expect(status.get('.visually-hidden').text()).toBe('troubleshooting.driver_status_unsupported')
    wrapper.unmount()
  })

  it.each(['disabled', 'disable', 'false', 'no', 'off', '0', false, 0])('hides driver status and skips status checks when controller is %j', async controller => {
    const wrapper = await mountTroubleshooting('windows', { controller })

    expect(wrapper.find('.virtual-gamepad-card').exists()).toBe(false)
    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/status')
    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/license')
    wrapper.unmount()
  })

  it.each(['linux', 'macos', 'freebsd'])('does not show a driver card or query driver status on %s', async platform => {
    const wrapper = await mountTroubleshooting(platform)

    expect(wrapper.find('.virtual-gamepad-card').exists()).toBe(false)
    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/status')
    expect(fetch).not.toHaveBeenCalledWith('./api/virtual-input/license')
    wrapper.unmount()
  })
})


describe('paired client permission editor', () => {
  it('expands a client editor and saves permission bits and virtual display settings', async () => {
    const client = {
      uuid: 'client-1',
      name: 'Living Room',
      enabled: true,
      perm: 0x00000100,
      always_use_virtual_display: false,
      display_mode: '',
      allow_client_commands: true,
    }
    const wrapper = await mountTroubleshooting('windows', { clients: [client] })

    expect(wrapper.find('#client-editor-client-1').exists()).toBe(false)
    expect(wrapper.get('#edit-client-client-1').attributes('aria-expanded')).toBe('false')

    await wrapper.get('#edit-client-client-1').trigger('click')
    expect(wrapper.get('#edit-client-client-1').attributes('aria-expanded')).toBe('true')
    const editor = wrapper.get('#client-editor-client-1')
    const checkboxes = editor.findAll('.client-permission-checkbox')
    expect(checkboxes).toHaveLength(8)
    expect(checkboxes.map(cb => cb.attributes('data-permission'))).toEqual([
      'list', 'view', 'launch', 'input_controller', 'input_mouse', 'input_kbd', 'input_touch', 'input_pen',
    ])
    expect(checkboxes.map(cb => Number(cb.attributes('data-bit')))).toEqual([
      0x01000000, 0x02000000, 0x04000000, 0x00000100, 0x00000800, 0x00001000, 0x00000200, 0x00000400,
    ])
    expect(editor.get('#client-permission-input_controller-client-1').element.checked).toBe(true)
    expect(editor.get('#client-permission-list-client-1').element.checked).toBe(false)

    await editor.get('#client-permission-list-client-1').setValue(true)
    await editor.get('#client-permission-input_controller-client-1').setValue(false)
    await editor.get('#client-virtual-display-client-1').setValue(true)
    await editor.get('#client-display-mode-client-1').setValue('1920x1080x60')
    await editor.get('#client-allow-commands-client-1').setValue(false)
    await editor.get('.client-save-button').trigger('click')
    await flushPromises()

    const updateCall = fetch.mock.calls.find(([url]) => url === './api/clients/update')
    expect(updateCall).toBeTruthy()
    expect(updateCall[1].method).toBe('POST')
    expect(JSON.parse(updateCall[1].body)).toEqual({
      uuid: 'client-1',
      perm: 0x01000000,
      always_use_virtual_display: true,
      display_mode: '1920x1080x60',
      allow_client_commands: false,
    })
    wrapper.unmount()
  })

  it('computes every permission bit against the Apollo PERM mask', async () => {
    const wrapper = await mountTroubleshooting('windows', {
      clients: [{
        uuid: 'client-2',
        name: 'Bedroom',
        enabled: true,
        perm: 0,
        always_use_virtual_display: false,
        display_mode: '',
        allow_client_commands: true,
      }],
    })
    await wrapper.get('#edit-client-client-2').trigger('click')
    const editor = wrapper.get('#client-editor-client-2')
    for (const key of ['list', 'view', 'launch', 'input_controller', 'input_mouse', 'input_kbd', 'input_touch', 'input_pen']) {
      await editor.get(`#client-permission-${key}-client-2`).setValue(true)
    }
    await editor.get('.client-save-button').trigger('click')
    await flushPromises()

    const updateCall = fetch.mock.calls.find(([url]) => url === './api/clients/update')
    expect(JSON.parse(updateCall[1].body).perm).toBe(0x07001f00)
    wrapper.unmount()
  })

  it('keeps the enabled toggle and unpair controls working', async () => {
    const wrapper = await mountTroubleshooting('windows', {
      clients: [{
        uuid: 'client-3',
        name: 'Kitchen',
        enabled: true,
        perm: 0x071f1f00,
        always_use_virtual_display: false,
        display_mode: '',
        allow_client_commands: true,
      }],
    })

    await wrapper.get('#toggle-client-3').setValue(false)
    await flushPromises()
    const updateCall = fetch.mock.calls.find(([url, options]) => url === './api/clients/update' && options.body.includes('"enabled"'))
    expect(JSON.parse(updateCall[1].body)).toEqual({ uuid: 'client-3', enabled: false })

    await wrapper.get('#edit-client-client-3').trigger('click')
    expect(wrapper.find('#client-editor-client-3').exists()).toBe(true)
    await wrapper.get('#client-editor-client-3 .btn-secondary').trigger('click')
    expect(wrapper.find('#client-editor-client-3').exists()).toBe(false)
    wrapper.unmount()
  })
})

describe('OTP pairing card', () => {
  function stubPinFetch(otpResponse = { ok: true, json: async () => ({ status: true, otp: '1234' }) }) {
    const fetchMock = vi.fn(async (url, options) => {
      if (url === './api/pin' && options?.method === 'GET') {
        return { ok: true, json: async () => ({ pairings: [] }) }
      }
      if (url === './api/pin' && options?.method === 'DELETE') {
        return { ok: true, json: async () => ({ status: true }) }
      }
      if (url === './api/otp') {
        return typeof otpResponse === 'function' ? otpResponse() : otpResponse
      }
      return { ok: true, json: async () => ({ status: true }) }
    })
    vi.stubGlobal('fetch', fetchMock)
    return fetchMock
  }

  function mountPin() {
    return mount(Pin, {
      global: {
        mocks: {
          $t: (key, params) => params ? `${key}:${JSON.stringify(params)}` : key,
        },
        provide: { i18n: { t: key => key } },
        stubs: { Navbar: true },
      },
    })
  }

  it('collapses OTP pairing by default and generates a 4-digit PIN valid for 180 seconds', async () => {
    const fetchMock = stubPinFetch()
    const wrapper = mountPin()
    await flushPromises()

    expect(wrapper.find('#otp-pairing-panel').exists()).toBe(false)
    expect(wrapper.get('#otp-toggle').attributes('aria-expanded')).toBe('false')
    await wrapper.get('#otp-toggle').trigger('click')
    expect(wrapper.find('#otp-pairing-panel').exists()).toBe(true)
    expect(wrapper.get('#otp-toggle').attributes('aria-expanded')).toBe('true')

    const generate = wrapper.get('#otp-generate')
    expect(generate.element.disabled).toBe(true)
    await wrapper.get('#otp-passphrase').setValue('abc')
    expect(generate.element.disabled).toBe(true)
    await wrapper.get('#otp-passphrase').setValue('secret')
    await wrapper.get('#otp-device-name').setValue('Steam Deck')
    expect(generate.element.disabled).toBe(false)

    await wrapper.get('#otp-pairing-panel form').trigger('submit')
    await flushPromises()

    const otpCall = fetchMock.mock.calls.find(([url]) => url === './api/otp')
    expect(otpCall).toBeTruthy()
    expect(otpCall[1].method).toBe('POST')
    expect(JSON.parse(otpCall[1].body)).toEqual({ passphrase: 'secret', deviceName: 'Steam Deck' })
    expect(wrapper.get('#otp-code').text()).toBe('1234')
    expect(wrapper.vm.otpRemaining).toBe(180)
    expect(wrapper.text()).toContain('"seconds":180')
    expect(wrapper.text()).toContain('pin.otp_success')

    wrapper.vm.otpExpiresAt = Date.now() - 1
    wrapper.vm.updateOtpRemaining()
    await wrapper.vm.$nextTick()
    expect(wrapper.vm.otp).toBe('')
    expect(wrapper.find('#otp-code').exists()).toBe(false)
    expect(wrapper.text()).toContain('pin.otp_expired')
    wrapper.unmount()
  })

  it('rejects short passphrases client-side and reports OTP request failures', async () => {
    const fetchMock = stubPinFetch({
      ok: false,
      json: async () => ({ status: false, error: 'Invalid passphrase' }),
    })
    const wrapper = mountPin()
    await flushPromises()
    await wrapper.get('#otp-toggle').trigger('click')

    await wrapper.get('#otp-passphrase').setValue('abc')
    await wrapper.vm.requestOtp()
    await flushPromises()
    expect(wrapper.text()).toContain('pin.otp_passphrase_error')
    expect(fetchMock.mock.calls.some(([url]) => url === './api/otp')).toBe(false)

    await wrapper.get('#otp-passphrase').setValue('secret')
    await wrapper.vm.requestOtp()
    await flushPromises()
    expect(wrapper.text()).toContain('Invalid passphrase')
    expect(wrapper.find('#otp-code').exists()).toBe(false)
    wrapper.unmount()
  })
})
