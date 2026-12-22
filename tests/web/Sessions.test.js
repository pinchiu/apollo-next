import { mount, flushPromises } from '@vue/test-utils'
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'

vi.mock('../../src_assets/common/assets/web/Navbar.vue', () => ({
  default: { name: 'Navbar', template: '<nav />' },
}))

import Sessions from '../../src_assets/common/assets/web/Sessions.vue'

function jsonResponse(payload, status = 200) {
  return {
    ok: status >= 200 && status < 300,
    status,
    json: async () => payload,
    clone() {
      return jsonResponse(payload, status)
    },
  }
}

describe('Sessions.vue — Live Connections, Host Telemetry & Session History', () => {
  let fetchMock

  beforeEach(() => {
    vi.useFakeTimers()
  })

  afterEach(() => {
    vi.useRealTimers()
    vi.restoreAllMocks()
  })

  function mountSessions(mockHandlers) {
    fetchMock = vi.fn(async (url, options = {}) => {
      const method = (options.method || 'GET').toUpperCase()
      const key = `${method} ${url}`
      if (mockHandlers[key]) {
        return jsonResponse(mockHandlers[key](options))
      }
      for (const [pattern, handler] of Object.entries(mockHandlers)) {
        if (pattern.endsWith('*') && key.startsWith(pattern.slice(0, -1))) {
          return jsonResponse(handler(options, url))
        }
      }
      return jsonResponse({ status: true })
    })
    vi.stubGlobal('fetch', fetchMock)

    return mount(Sessions, {
      global: {
        mocks: {
          $t: (key) => key,
        },
        stubs: {
          Navbar: true,
        },
      },
    })
  }

  it('renders active Moonlight sessions, HDR/codec badges, host telemetry, and history', async () => {
    const wrapper = mountSessions({
      'GET ./api/session/status': () => ({
        status: true,
        activeSessions: 1,
        appRunning: true,
        appName: 'Cyberpunk 2077',
        paused: false,
      }),
      'GET ./api/rtsp/sessions': () => ({
        status: true,
        sessions: [
          {
            uuid: 'live-session-1',
            client_uuid: 'client-1',
            device_name: 'Moonlight-Laptop',
            app_name: 'Cyberpunk 2077',
            client_ip: '192.168.1.42',
            codec: 'HEVC',
            state: 'RUNNING',
            width: 2560,
            height: 1440,
            fps: 120,
            encoder_bitrate_kbps: 80000,
            audio_channels: 6,
            hdr: true,
            yuv444: true,
            virtual_display: true,
            frames_sent: 12000,
            packets_sent: 36000,
            bytes_sent: 524288000,
            idr_requests: 1,
            client_reported_losses: 3,
            encode_latency_ms: 4.2,
            avg_encode_latency_ms: 3.8,
            peak_encode_latency_ms: 8.1,
            uptime_seconds: 125,
          },
        ],
      }),
      'GET ./api/host/stats': () => ({
        status: true,
        cpu_percent: 34.5,
        memory_used_mb: 16384,
        memory_total_mb: 32768,
        memory_percent: 50.0,
        gpu_name: 'NVIDIA GeForce RTX 4080',
        gpu_percent: 62.0,
        vram_used_mb: 6144,
        vram_total_mb: 16384,
        gpu_temp_c: 58.0,
        timestamp_unix: 1735000000,
      }),
      'GET ./api/history/sessions': () => ({
        status: true,
        total: 1,
        sessions: [
          {
            uuid: 'hist-1',
            device_name: 'Steam Deck',
            app_name: 'Desktop',
            client_ip: '192.168.1.88',
            codec: 'AV1',
            width: 1280,
            height: 800,
            fps: 90,
            hdr: true,
            yuv444: false,
            virtual_display: true,
            start_time_unix: 1734990000,
            duration_seconds: 900,
            avg_encode_latency_ms: 2.9,
            peak_encode_latency_ms: 6.4,
            client_reported_losses: 0,
            bytes_sent: 268435456,
          },
        ],
      }),
    })

    await flushPromises()

    expect(wrapper.find('[data-testid="active-sessions-badge"]').text()).toContain('1')
    const liveCard = wrapper.find('[data-testid="live-session-card"]')
    expect(liveCard.exists()).toBe(true)
    expect(liveCard.text()).toContain('Moonlight-Laptop')
    expect(liveCard.text()).toContain('192.168.1.42')
    expect(liveCard.text()).toContain('2560×1440 @ 120 FPS')
    expect(liveCard.text()).toContain('HEVC')
    expect(liveCard.text()).toContain('HDR10')
    expect(liveCard.text()).toContain('4:4:4')
    expect(liveCard.text()).toContain('80.0 Mbps')
    expect(liveCard.text()).toContain('4.2 ms')

    expect(wrapper.find('[data-testid="host-cpu-card"]').text()).toContain('34.5%')
    expect(wrapper.find('[data-testid="host-memory-card"]').text()).toContain('50.0%')
    expect(wrapper.find('[data-testid="host-gpu-card"]').text()).toContain('NVIDIA GeForce RTX 4080')
    expect(wrapper.find('[data-testid="host-gpu-card"]').text()).toContain('58°C')

    const rows = wrapper.findAll('[data-testid="history-row"]')
    expect(rows).toHaveLength(1)
    expect(rows[0].text()).toContain('Steam Deck')
    expect(rows[0].text()).toContain('AV1')

    wrapper.unmount()
  })

  it('invokes disconnect, delete history entry, and clear history APIs', async () => {
    const disconnectCalls = []
    const deleteCalls = []
    let clearCalled = false

    const wrapper = mountSessions({
      'GET ./api/session/status': () => ({ status: true, activeSessions: 1, appRunning: false, appName: '', paused: false }),
      'GET ./api/rtsp/sessions': () => ({
        status: true,
        sessions: [
          {
            uuid: 'live-99',
            client_uuid: 'client-99',
            device_name: 'LivingRoomTV',
            codec: 'H.264',
            state: 'RUNNING',
            width: 1920,
            height: 1080,
            fps: 60,
            encoder_bitrate_kbps: 20000,
            audio_channels: 2,
            hdr: false,
            yuv444: false,
            virtual_display: false,
            bytes_sent: 1000,
            encode_latency_ms: 2.0,
            avg_encode_latency_ms: 2.0,
            client_reported_losses: 0,
            idr_requests: 0,
            uptime_seconds: 10,
          },
        ],
      }),
      'GET ./api/host/stats': () => ({ status: true, cpu_percent: 10, memory_used_mb: 1024, memory_total_mb: 8192, memory_percent: 12.5 }),
      'GET ./api/history/sessions': () => ({
        status: true,
        total: 1,
        sessions: [{ uuid: 'hist-del-1', device_name: 'OldPC', codec: 'HEVC', width: 1920, height: 1080, fps: 60, duration_seconds: 60, bytes_sent: 1024, client_reported_losses: 0, avg_encode_latency_ms: 1.5, peak_encode_latency_ms: 3.0 }],
      }),
      'POST ./api/clients/disconnect': (opts) => {
        disconnectCalls.push(JSON.parse(opts.body))
        return { status: true }
      },
      'DELETE ./api/history/sessions/*': (_opts, url) => {
        deleteCalls.push(url)
        return { status: true }
      },
      'POST ./api/history/sessions/clear': () => {
        clearCalled = true
        return { status: true }
      },
    })

    await flushPromises()

    await wrapper.find('[data-testid="disconnect-session-btn"]').trigger('click')
    await flushPromises()
    expect(disconnectCalls).toEqual([{ session_uuid: 'live-99', uuid: 'client-99' }])

    await wrapper.find('[data-testid="delete-history-btn"]').trigger('click')
    await flushPromises()
    expect(deleteCalls).toEqual(['./api/history/sessions/hist-del-1'])

    await wrapper.find('[data-testid="clear-history-btn"]').trigger('click')
    await flushPromises()
    expect(clearCalled).toBe(true)

    wrapper.unmount()
  })

  it('shows clean empty states when idle and no history exists', async () => {
    const wrapper = mountSessions({
      'GET ./api/session/status': () => ({ status: true, activeSessions: 0, appRunning: false, appName: '', paused: false }),
      'GET ./api/rtsp/sessions': () => ({ status: true, sessions: [] }),
      'GET ./api/host/stats': () => ({ status: true, cpu_percent: 5, memory_used_mb: 2048, memory_total_mb: 16384, memory_percent: 12.5 }),
      'GET ./api/history/sessions': () => ({ status: true, total: 0, sessions: [] }),
    })

    await flushPromises()

    expect(wrapper.find('[data-testid="no-live-sessions"]').exists()).toBe(true)
    expect(wrapper.find('[data-testid="empty-history"]').exists()).toBe(true)

    wrapper.unmount()
  })
})
