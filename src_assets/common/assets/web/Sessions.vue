<template>
  <div>
    <Navbar />
    <div id="content" class="container my-4">
      <!-- Page Header & Controls -->
      <div class="d-flex flex-wrap justify-content-between align-items-center gap-2 mb-4">
        <div>
          <h1 class="mb-1 d-flex align-items-center gap-2">
            <Activity :size="28" />
            {{ $t('sessions.title') }}
          </h1>
          <p class="text-body-secondary mb-0">{{ $t('sessions.subtitle') }}</p>
        </div>
        <div class="d-flex align-items-center gap-2">
          <span
            class="badge fs-6 px-3 py-2"
            :class="sessionStatus.activeSessions > 0 ? 'text-bg-success' : 'text-bg-secondary'"
            data-testid="active-sessions-badge"
          >
            {{ sessionStatus.activeSessions }} {{ $t('sessions.active_badge') }}
          </span>
          <button
            type="button"
            class="btn btn-outline-secondary btn-sm d-flex align-items-center gap-1"
            @click="toggleAutoRefresh"
          >
            <Pause v-if="autoRefresh" :size="15" />
            <Play v-else :size="15" />
            {{ autoRefresh ? $t('sessions.pause_refresh') : $t('sessions.resume_refresh') }}
          </button>
          <button
            type="button"
            class="btn btn-outline-primary btn-sm d-flex align-items-center gap-1"
            :disabled="loading"
            @click="refreshAll"
          >
            <RefreshCw :size="15" />
            {{ $t('sessions.refresh') }}
          </button>
        </div>
      </div>

      <!-- Current App Status Banner -->
      <div v-if="sessionStatus.appRunning" class="alert alert-info d-flex flex-wrap justify-content-between align-items-center gap-2 mb-4">
        <div>
          <strong>{{ $t('sessions.running_app') }}:</strong>
          <span class="ms-1">{{ sessionStatus.appName || '-' }}</span>
          <span v-if="sessionStatus.paused" class="badge text-bg-warning ms-2">
            {{ $t('sessions.paused') }}
          </span>
        </div>
        <button
          type="button"
          class="btn btn-sm btn-danger"
          :disabled="closingApp"
          @click="closeRunningApp"
        >
          {{ $t('sessions.close_app') }}
        </button>
      </div>

      <!-- 1. Live Connections Section -->
      <div class="card mb-4">
        <div class="card-header d-flex justify-content-between align-items-center">
          <h2 class="h5 mb-0 d-flex align-items-center gap-2">
            <Wifi :size="18" />
            {{ $t('sessions.live_connections') }}
          </h2>
          <small class="text-body-secondary">Moonlight / RTSP</small>
        </div>
        <div class="card-body">
          <div v-if="liveSessions.length === 0" class="text-center text-body-secondary py-4" data-testid="no-live-sessions">
            {{ $t('sessions.no_active_sessions') }}
          </div>

          <div v-else class="d-flex flex-column gap-3">
            <div
              v-for="session in liveSessions"
              :key="session.uuid"
              class="border rounded p-3"
              data-testid="live-session-card"
            >
              <div class="d-flex flex-wrap justify-content-between align-items-start gap-2 mb-3">
                <div>
                  <div class="d-flex flex-wrap align-items-center gap-2">
                    <h3 class="h5 mb-0">{{ session.device_name || $t('sessions.unknown_device') }}</h3>
                    <span class="badge text-bg-success">{{ session.state }}</span>
                    <span class="badge text-bg-primary">{{ session.codec }}</span>
                    <span v-if="session.hdr" class="badge text-bg-warning">HDR10</span>
                    <span v-else class="badge text-bg-secondary">SDR</span>
                    <span v-if="session.yuv444" class="badge text-bg-info">4:4:4</span>
                    <span v-if="session.virtual_display" class="badge text-bg-dark">
                      {{ $t('sessions.virtual_display') }}
                    </span>
                  </div>
                  <div class="small text-body-secondary mt-1">
                    <span v-if="session.app_name">{{ session.app_name }}</span>
                    <span v-if="session.client_ip" class="ms-2 font-monospace">{{ session.client_ip }}</span>
                    <span class="ms-2">{{ session.width }}×{{ session.height }} @ {{ session.fps }} FPS</span>
                    <span class="ms-2">{{ formatAudioChannels(session.audio_channels) }}</span>
                  </div>
                </div>
                <button
                  type="button"
                  class="btn btn-outline-danger btn-sm d-flex align-items-center gap-1"
                  :disabled="disconnectingId === session.uuid"
                  data-testid="disconnect-session-btn"
                  @click="disconnectSession(session)"
                >
                  <Power :size="15" />
                  {{ $t('sessions.disconnect') }}
                </button>
              </div>

              <!-- Live Metric Tiles -->
              <div class="row g-2 mb-3">
                <div class="col-6 col-md-3">
                  <div class="p-2 rounded bg-body-tertiary">
                    <div class="small text-body-secondary">{{ $t('sessions.bitrate') }}</div>
                    <div class="fw-semibold">{{ formatBitrate(session.encoder_bitrate_kbps) }}</div>
                  </div>
                </div>
                <div class="col-6 col-md-3">
                  <div class="p-2 rounded bg-body-tertiary">
                    <div class="small text-body-secondary">{{ $t('sessions.encode_latency') }}</div>
                    <div class="fw-semibold">
                      {{ formatMs(session.encode_latency_ms) }}
                      <small class="text-body-secondary fw-normal">
                        ({{ $t('sessions.avg') }} {{ formatMs(session.avg_encode_latency_ms) }})
                      </small>
                    </div>
                  </div>
                </div>
                <div class="col-6 col-md-3">
                  <div class="p-2 rounded bg-body-tertiary">
                    <div class="small text-body-secondary">{{ $t('sessions.packet_loss') }}</div>
                    <div class="fw-semibold" :class="session.client_reported_losses > 0 ? 'text-warning' : ''">
                      {{ session.client_reported_losses }}
                      <small class="text-body-secondary fw-normal">
                        (IDR: {{ session.idr_requests }})
                      </small>
                    </div>
                  </div>
                </div>
                <div class="col-6 col-md-3">
                  <div class="p-2 rounded bg-body-tertiary">
                    <div class="small text-body-secondary">{{ $t('sessions.uptime') }}</div>
                    <div class="fw-semibold">
                      {{ formatDuration(session.uptime_seconds) }}
                      <small class="text-body-secondary fw-normal">
                        ({{ formatBytes(session.bytes_sent) }})
                      </small>
                    </div>
                  </div>
                </div>
              </div>

              <!-- Live Session Sparkline Charts -->
              <div v-if="getSessionHistoryPoints(session.uuid).length >= 2" class="row g-3">
                <div class="col-md-6">
                  <div class="border rounded p-2">
                    <div class="d-flex justify-content-between small mb-1">
                      <span class="text-body-secondary">{{ $t('sessions.latency_chart') }}</span>
                      <span class="fw-semibold">{{ formatMs(session.encode_latency_ms) }}</span>
                    </div>
                    <svg class="telemetry-chart w-100" viewBox="0 0 300 64" preserveAspectRatio="none">
                      <polygon
                        :points="buildAreaPoints(getSessionHistoryPoints(session.uuid).map((p) => p.latencyMs), 300, 64, 25)"
                        fill="rgba(13, 110, 253, 0.16)"
                      />
                      <polyline
                        :points="buildLinePoints(getSessionHistoryPoints(session.uuid).map((p) => p.latencyMs), 300, 64, 25)"
                        fill="none"
                        stroke="#0d6efd"
                        stroke-width="2"
                      />
                    </svg>
                  </div>
                </div>
                <div class="col-md-6">
                  <div class="border rounded p-2">
                    <div class="d-flex justify-content-between small mb-1">
                      <span class="text-body-secondary">{{ $t('sessions.throughput_chart') }}</span>
                      <span class="fw-semibold">
                        {{ latestThroughputMbps(session.uuid).toFixed(1) }} Mbps
                      </span>
                    </div>
                    <svg class="telemetry-chart w-100" viewBox="0 0 300 64" preserveAspectRatio="none">
                      <polygon
                        :points="buildAreaPoints(getSessionHistoryPoints(session.uuid).map((p) => p.throughputMbps), 300, 64, Math.max(20, session.encoder_bitrate_kbps / 1000))"
                        fill="rgba(25, 135, 84, 0.16)"
                      />
                      <polyline
                        :points="buildLinePoints(getSessionHistoryPoints(session.uuid).map((p) => p.throughputMbps), 300, 64, Math.max(20, session.encoder_bitrate_kbps / 1000))"
                        fill="none"
                        stroke="#198754"
                        stroke-width="2"
                      />
                    </svg>
                  </div>
                </div>
              </div>
            </div>
          </div>
        </div>
      </div>

      <!-- 2. Host CPU / Memory / GPU Live Charts -->
      <div class="card mb-4">
        <div class="card-header d-flex justify-content-between align-items-center">
          <h2 class="h5 mb-0 d-flex align-items-center gap-2">
            <Cpu :size="18" />
            {{ $t('sessions.host_telemetry') }}
          </h2>
          <small class="text-body-secondary">{{ $t('sessions.live_window') }}</small>
        </div>
        <div class="card-body">
          <div class="row g-3">
            <!-- CPU Card -->
            <div class="col-md-4">
              <div class="border rounded p-3 h-100" data-testid="host-cpu-card">
                <div class="d-flex justify-content-between align-items-baseline mb-2">
                  <span class="fw-semibold">{{ $t('sessions.cpu') }}</span>
                  <span class="fs-5 fw-bold">{{ formatPercent(hostStats.cpu_percent) }}</span>
                </div>
                <div class="progress mb-2" style="height: 6px;">
                  <div
                    class="progress-bar bg-primary"
                    role="progressbar"
                    :style="{ width: `${clampPercent(hostStats.cpu_percent)}%` }"
                  ></div>
                </div>
                <svg class="telemetry-chart w-100" viewBox="0 0 300 72" preserveAspectRatio="none">
                  <polygon :points="buildAreaPoints(cpuHistory, 300, 72, 100)" fill="rgba(13, 110, 253, 0.18)" />
                  <polyline :points="buildLinePoints(cpuHistory, 300, 72, 100)" fill="none" stroke="#0d6efd" stroke-width="2" />
                </svg>
              </div>
            </div>

            <!-- Memory Card -->
            <div class="col-md-4">
              <div class="border rounded p-3 h-100" data-testid="host-memory-card">
                <div class="d-flex justify-content-between align-items-baseline mb-2">
                  <span class="fw-semibold">{{ $t('sessions.memory') }}</span>
                  <span class="fs-5 fw-bold">{{ formatPercent(hostStats.memory_percent) }}</span>
                </div>
                <div class="small text-body-secondary mb-2">
                  {{ formatMbToGb(hostStats.memory_used_mb) }} / {{ formatMbToGb(hostStats.memory_total_mb) }} GB
                </div>
                <div class="progress mb-2" style="height: 6px;">
                  <div
                    class="progress-bar bg-success"
                    role="progressbar"
                    :style="{ width: `${clampPercent(hostStats.memory_percent)}%` }"
                  ></div>
                </div>
                <svg class="telemetry-chart w-100" viewBox="0 0 300 72" preserveAspectRatio="none">
                  <polygon :points="buildAreaPoints(memoryHistory, 300, 72, 100)" fill="rgba(25, 135, 84, 0.18)" />
                  <polyline :points="buildLinePoints(memoryHistory, 300, 72, 100)" fill="none" stroke="#198754" stroke-width="2" />
                </svg>
              </div>
            </div>

            <!-- GPU / VRAM Card -->
            <div class="col-md-4">
              <div class="border rounded p-3 h-100" data-testid="host-gpu-card">
                <div class="d-flex justify-content-between align-items-baseline mb-1">
                  <span class="fw-semibold">{{ $t('sessions.gpu') }}</span>
                  <span class="fs-5 fw-bold">
                    {{ hostStats.gpu_percent !== null && hostStats.gpu_percent !== undefined ? formatPercent(hostStats.gpu_percent) : '-' }}
                  </span>
                </div>
                <div class="small text-body-secondary text-truncate mb-2" :title="hostStats.gpu_name || ''">
                  {{ hostStats.gpu_name || $t('sessions.gpu_unavailable') }}
                  <span v-if="hostStats.vram_total_mb > 0">
                    · VRAM {{ hostStats.vram_used_mb }} / {{ hostStats.vram_total_mb }} MB
                  </span>
                  <span v-if="hostStats.gpu_temp_c !== null && hostStats.gpu_temp_c !== undefined">
                    · {{ hostStats.gpu_temp_c }}°C
                  </span>
                </div>
                <div class="progress mb-2" style="height: 6px;">
                  <div
                    class="progress-bar bg-warning"
                    role="progressbar"
                    :style="{ width: `${clampPercent(hostStats.gpu_percent ?? 0)}%` }"
                  ></div>
                </div>
                <svg class="telemetry-chart w-100" viewBox="0 0 300 72" preserveAspectRatio="none">
                  <polygon :points="buildAreaPoints(gpuHistory, 300, 72, 100)" fill="rgba(255, 193, 7, 0.22)" />
                  <polyline :points="buildLinePoints(gpuHistory, 300, 72, 100)" fill="none" stroke="#d99b00" stroke-width="2" />
                </svg>
              </div>
            </div>
          </div>
        </div>
      </div>

      <!-- 3. Session History Section -->
      <div class="card">
        <div class="card-header d-flex flex-wrap justify-content-between align-items-center gap-2">
          <h2 class="h5 mb-0 d-flex align-items-center gap-2">
            <History :size="18" />
            {{ $t('sessions.history_title') }}
            <span class="badge text-bg-secondary">{{ historyEntries.length }}</span>
          </h2>
          <button
            v-if="historyEntries.length > 0"
            type="button"
            class="btn btn-outline-danger btn-sm d-flex align-items-center gap-1"
            data-testid="clear-history-btn"
            @click="clearHistory"
          >
            <Trash2 :size="15" />
            {{ $t('sessions.clear_history') }}
          </button>
        </div>
        <div class="card-body p-0">
          <div v-if="historyEntries.length === 0" class="text-center text-body-secondary py-4" data-testid="empty-history">
            {{ $t('sessions.no_history') }}
          </div>
          <div v-else class="table-responsive">
            <table class="table table-hover align-middle mb-0" data-testid="history-table">
              <thead>
                <tr>
                  <th>{{ $t('sessions.col_time') }}</th>
                  <th>{{ $t('sessions.col_device') }}</th>
                  <th>{{ $t('sessions.col_app') }}</th>
                  <th>{{ $t('sessions.col_stream') }}</th>
                  <th>{{ $t('sessions.col_duration') }}</th>
                  <th>{{ $t('sessions.col_latency') }}</th>
                  <th>{{ $t('sessions.col_loss') }}</th>
                  <th>{{ $t('sessions.col_data') }}</th>
                  <th class="text-end">{{ $t('sessions.col_actions') }}</th>
                </tr>
              </thead>
              <tbody>
                <tr v-for="item in historyEntries" :key="item.uuid" data-testid="history-row">
                  <td class="text-nowrap small">{{ formatTimestamp(item.start_time_unix) }}</td>
                  <td>
                    <div class="fw-semibold">{{ item.device_name || '-' }}</div>
                    <div v-if="item.client_ip" class="small text-body-secondary font-monospace">{{ item.client_ip }}</div>
                  </td>
                  <td>{{ item.app_name || '-' }}</td>
                  <td class="text-nowrap">
                    <div>{{ item.width }}×{{ item.height }} @ {{ item.fps }} FPS</div>
                    <div class="d-flex flex-wrap gap-1 mt-1">
                      <span class="badge text-bg-primary">{{ item.codec }}</span>
                      <span v-if="item.hdr" class="badge text-bg-warning">HDR10</span>
                      <span v-if="item.yuv444" class="badge text-bg-info">4:4:4</span>
                      <span v-if="item.virtual_display" class="badge text-bg-dark">VDD</span>
                    </div>
                  </td>
                  <td class="text-nowrap">{{ formatDuration(item.duration_seconds) }}</td>
                  <td class="text-nowrap small">
                    {{ formatMs(item.avg_encode_latency_ms) }}
                    <span class="text-body-secondary">/ {{ formatMs(item.peak_encode_latency_ms) }}</span>
                  </td>
                  <td>{{ item.client_reported_losses }}</td>
                  <td class="text-nowrap">{{ formatBytes(item.bytes_sent) }}</td>
                  <td class="text-end">
                    <button
                      type="button"
                      class="btn btn-outline-danger btn-sm"
                      :aria-label="$t('sessions.delete_entry')"
                      data-testid="delete-history-btn"
                      @click="deleteHistoryEntry(item.uuid)"
                    >
                      <Trash2 :size="14" />
                    </button>
                  </td>
                </tr>
              </tbody>
            </table>
          </div>
        </div>
      </div>
    </div>
  </div>
</template>

<script>
import {
  Activity,
  Cpu,
  History,
  Pause,
  Play,
  Power,
  RefreshCw,
  Trash2,
  Wifi,
} from '@lucide/vue'
import Navbar from './Navbar.vue'
import { apiFetch } from './fetch_utils.js'

const MAX_CHART_POINTS = 60

export default {
  components: {
    Navbar,
    Activity,
    Cpu,
    History,
    Pause,
    Play,
    Power,
    RefreshCw,
    Trash2,
    Wifi,
  },
  data() {
    return {
      loading: false,
      closingApp: false,
      disconnectingId: null,
      autoRefresh: true,
      pollTimer: null,
      sessionStatus: {
        activeSessions: 0,
        appRunning: false,
        appName: '',
        paused: false,
      },
      liveSessions: [],
      historyEntries: [],
      hostStats: {
        cpu_percent: 0,
        memory_used_mb: 0,
        memory_total_mb: 0,
        memory_percent: 0,
        gpu_name: '',
        gpu_percent: null,
        vram_used_mb: 0,
        vram_total_mb: 0,
        gpu_temp_c: null,
      },
      cpuHistory: [],
      memoryHistory: [],
      gpuHistory: [],
      sessionSeries: {},
    }
  },
  mounted() {
    this.refreshAll()
    this.startPolling()
  },
  beforeUnmount() {
    this.stopPolling()
  },
  methods: {
    startPolling() {
      this.stopPolling()
      if (!this.autoRefresh) return
      this.pollTimer = setInterval(() => {
        this.pollLiveAndHost()
      }, 2000)
    },
    stopPolling() {
      if (this.pollTimer !== null) {
        clearInterval(this.pollTimer)
        this.pollTimer = null
      }
    },
    toggleAutoRefresh() {
      this.autoRefresh = !this.autoRefresh
      if (this.autoRefresh) {
        this.startPolling()
      } else {
        this.stopPolling()
      }
    },
    async refreshAll() {
      this.loading = true
      try {
        await Promise.all([
          this.pollLiveAndHost(),
          this.fetchHistory(),
        ])
      } finally {
        this.loading = false
      }
    },
    async pollLiveAndHost() {
      const prevActiveCount = this.liveSessions.length
      await Promise.all([
        this.fetchSessionStatus(),
        this.fetchLiveSessions(),
        this.fetchHostStats(),
      ])
      if (prevActiveCount > this.liveSessions.length) {
        this.fetchHistory()
      }
    },
    async fetchSessionStatus() {
      try {
        const resp = await apiFetch('./api/session/status')
        if (!resp.ok) return
        const data = await resp.json()
        this.sessionStatus = {
          activeSessions: data.activeSessions ?? 0,
          appRunning: Boolean(data.appRunning),
          appName: data.appName ?? '',
          paused: Boolean(data.paused),
        }
      } catch (e) {
        console.debug('Failed to fetch session status', e)
      }
    },
    async fetchLiveSessions() {
      try {
        const resp = await apiFetch('./api/rtsp/sessions')
        if (!resp.ok) return
        const data = await resp.json()
        const sessions = Array.isArray(data.sessions) ? data.sessions : []
        this.liveSessions = sessions
        this.updateSessionSeries(sessions)
      } catch (e) {
        console.debug('Failed to fetch live RTSP sessions', e)
      }
    },
    async fetchHostStats() {
      try {
        const resp = await apiFetch('./api/host/stats')
        if (!resp.ok) return
        const data = await resp.json()
        this.hostStats = {
          cpu_percent: Number(data.cpu_percent ?? 0),
          memory_used_mb: Number(data.memory_used_mb ?? 0),
          memory_total_mb: Number(data.memory_total_mb ?? 0),
          memory_percent: Number(data.memory_percent ?? 0),
          gpu_name: data.gpu_name ?? '',
          gpu_percent: data.gpu_percent ?? null,
          vram_used_mb: Number(data.vram_used_mb ?? 0),
          vram_total_mb: Number(data.vram_total_mb ?? 0),
          gpu_temp_c: data.gpu_temp_c ?? null,
        }
        this.pushBounded(this.cpuHistory, this.clampPercent(this.hostStats.cpu_percent))
        this.pushBounded(this.memoryHistory, this.clampPercent(this.hostStats.memory_percent))
        this.pushBounded(this.gpuHistory, this.clampPercent(this.hostStats.gpu_percent ?? 0))
      } catch (e) {
        console.debug('Failed to fetch host stats', e)
      }
    },
    async fetchHistory() {
      try {
        const resp = await apiFetch('./api/history/sessions')
        if (!resp.ok) return
        const data = await resp.json()
        this.historyEntries = Array.isArray(data.sessions) ? data.sessions : []
      } catch (e) {
        console.debug('Failed to fetch session history', e)
      }
    },
    async disconnectSession(session) {
      this.disconnectingId = session.uuid
      try {
        await apiFetch('./api/clients/disconnect', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({
            session_uuid: session.uuid,
            uuid: session.client_uuid || '',
          }),
        })
        await this.refreshAll()
      } finally {
        this.disconnectingId = null
      }
    },
    async closeRunningApp() {
      this.closingApp = true
      try {
        await apiFetch('./api/apps/close', { method: 'POST' })
        await this.refreshAll()
      } finally {
        this.closingApp = false
      }
    },
    async deleteHistoryEntry(uuid) {
      await apiFetch(`./api/history/sessions/${encodeURIComponent(uuid)}`, {
        method: 'DELETE',
      })
      await this.fetchHistory()
    },
    async clearHistory() {
      await apiFetch('./api/history/sessions/clear', {
        method: 'POST',
      })
      await this.fetchHistory()
    },
    updateSessionSeries(sessions) {
      const nowMs = Date.now()
      const activeIds = new Set(sessions.map((s) => s.uuid))
      for (const id of Object.keys(this.sessionSeries)) {
        if (!activeIds.has(id)) {
          delete this.sessionSeries[id]
        }
      }
      for (const s of sessions) {
        if (!this.sessionSeries[s.uuid]) {
          this.sessionSeries[s.uuid] = []
        }
        const series = this.sessionSeries[s.uuid]
        const prev = series.length > 0 ? series[series.length - 1] : null
        let throughputMbps = 0
        if (prev && nowMs > prev.ts && s.bytes_sent >= prev.bytes) {
          const dtSec = (nowMs - prev.ts) / 1000
          throughputMbps = ((s.bytes_sent - prev.bytes) * 8) / (dtSec * 1_000_000)
        }
        series.push({
          ts: nowMs,
          bytes: s.bytes_sent ?? 0,
          latencyMs: Number(s.encode_latency_ms ?? 0),
          throughputMbps,
        })
        if (series.length > MAX_CHART_POINTS) {
          series.shift()
        }
      }
    },
    getSessionHistoryPoints(uuid) {
      return this.sessionSeries[uuid] ?? []
    },
    latestThroughputMbps(uuid) {
      const pts = this.getSessionHistoryPoints(uuid)
      return pts.length > 0 ? pts[pts.length - 1].throughputMbps : 0
    },
    pushBounded(arr, value) {
      arr.push(value)
      if (arr.length > MAX_CHART_POINTS) {
        arr.shift()
      }
    },
    clampPercent(val) {
      const num = Number(val)
      if (!Number.isFinite(num)) return 0
      return Math.max(0, Math.min(100, num))
    },
    buildLinePoints(values, width, height, minMax) {
      if (!values || values.length === 0) return ''
      const maxVal = Math.max(minMax, ...values)
      const step = values.length > 1 ? width / (values.length - 1) : width
      return values
        .map((v, idx) => {
          const x = (idx * step).toFixed(1)
          const ratio = maxVal > 0 ? Math.max(0, Math.min(1, v / maxVal)) : 0
          const y = (height - ratio * (height - 4) - 2).toFixed(1)
          return `${x},${y}`
        })
        .join(' ')
    },
    buildAreaPoints(values, width, height, minMax) {
      const line = this.buildLinePoints(values, width, height, minMax)
      if (!line) return ''
      return `0,${height} ${line} ${width},${height}`
    },
    formatPercent(val) {
      return `${this.clampPercent(val).toFixed(1)}%`
    },
    formatMs(val) {
      const num = Number(val ?? 0)
      return `${Number.isFinite(num) ? num.toFixed(1) : '0.0'} ms`
    },
    formatBitrate(kbps) {
      const num = Number(kbps ?? 0)
      if (num >= 1000) return `${(num / 1000).toFixed(1)} Mbps`
      return `${num} kbps`
    },
    formatAudioChannels(ch) {
      if (ch === 8) return '7.1'
      if (ch === 6) return '5.1'
      return '2.0'
    },
    formatMbToGb(mb) {
      return (Number(mb ?? 0) / 1024).toFixed(1)
    },
    formatBytes(bytes) {
      const num = Number(bytes ?? 0)
      if (num >= 1024 * 1024 * 1024) return `${(num / (1024 * 1024 * 1024)).toFixed(2)} GB`
      if (num >= 1024 * 1024) return `${(num / (1024 * 1024)).toFixed(1)} MB`
      if (num >= 1024) return `${(num / 1024).toFixed(1)} KB`
      return `${num} B`
    },
    formatDuration(seconds) {
      const total = Math.max(0, Math.floor(Number(seconds ?? 0)))
      const h = Math.floor(total / 3600)
      const m = Math.floor((total % 3600) / 60)
      const s = total % 60
      if (h > 0) return `${h}h ${String(m).padStart(2, '0')}m ${String(s).padStart(2, '0')}s`
      return `${m}m ${String(s).padStart(2, '0')}s`
    },
    formatTimestamp(unixSeconds) {
      if (!unixSeconds) return '-'
      return new Date(unixSeconds * 1000).toLocaleString()
    },
  },
}
</script>

<style scoped>
.telemetry-chart {
  display: block;
  height: 68px;
}
</style>
