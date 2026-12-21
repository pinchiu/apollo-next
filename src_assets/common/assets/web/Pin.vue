<template>
  <Navbar></Navbar>
  <div id="content" class="container">
    <h1 class="my-4 text-center">{{ $t('pin.pin_pairing') }}</h1>
    <form class="form d-flex flex-column align-items-center" id="form" @submit.prevent="registerDevice">
      <div class="card flex-column d-flex p-4 mb-4">
        <div class="input-group mt-2">
          <label for="pairing-input" class="visually-hidden">{{ $t('pin.select_pairing') }}</label>
          <span class="input-group-text">
            <user-round-search :size="18" class="icon"></user-round-search>
          </span>
          <select v-model="selectedPairingId" class="form-select" id="pairing-input" required>
            <option disabled value="">
              {{ pendingPairings.length ? $t('pin.select_pairing') : $t('pin.no_pending_pairings') }}
            </option>
            <option v-for="pairing in pendingPairings" :key="pairing.id" :value="pairing.id">
              {{ pairing.name || $t('pin.unknown_device') }} — {{ pairing.address || $t('pin.unknown_address') }}
            </option>
          </select>
          <button
            type="button"
            class="btn btn-outline-danger"
            :disabled="!selectedPairingId"
            :title="$t('pin.cancel_pairing')"
            @click="cancelSelectedPairing"
          >
            <x :size="18" class="icon"></x>
          </button>
        </div>
        <div class="input-group mt-2">
          <label for="pin-input" class="visually-hidden">{{ $t('navbar.pin') }}</label>
          <span class="input-group-text">
            <hash :size="18" class="icon"></hash>
          </span>
          <input v-model="pin" type="text" pattern="\d{4}" maxlength="4" inputmode="numeric" :placeholder="`${$t('navbar.pin')}`" id="pin-input" class="form-control" required />
        </div>
        <div class="input-group my-4">
          <label for="name-input" class="visually-hidden">{{ $t('pin.device_name') }}</label>
          <span class="input-group-text">
            <monitor :size="18" class="icon"></monitor>
          </span>
          <input v-model="name" type="text" :placeholder="`${$t('pin.device_name')}`" id="name-input" class="form-control" required />
        </div>
        <button type="submit" class="btn btn-primary">
          <forward :size="18" class="icon"></forward>
          {{ $t('pin.send') }}
        </button>
      </div>
      <div class="alert alert-warning">
        <b>{{ $t('_common.warning') }}</b> {{ $t('pin.warning_msg') }}
      </div>
      <div v-if="status" :class="`alert alert-${status.type}`" role="alert">{{ status.message }}</div>
    </form>
    <!-- Collapsible OTP Pairing -->
    <div class="card my-4 otp-pairing-card" style="width: 100%; max-width: 34rem;">
      <div class="card-header">
        <button
          id="otp-toggle"
          type="button"
          class="btn btn-link p-0 text-decoration-none d-flex align-items-center gap-2 w-100 text-start"
          :aria-expanded="showOtp ? 'true' : 'false'"
          aria-controls="otp-pairing-panel"
          @click="showOtp = !showOtp"
        >
          <chevron-down v-if="!showOtp" :size="18" class="icon"></chevron-down>
          <chevron-up v-else :size="18" class="icon"></chevron-up>
          <span>{{ $t('pin.otp_pairing') }}</span>
        </button>
      </div>
      <div v-if="showOtp" id="otp-pairing-panel" class="card-body">
        <p class="form-text mt-0">{{ $t('pin.otp_pairing_desc') }}</p>
        <form @submit.prevent="requestOtp">
          <div class="mb-3">
            <label for="otp-passphrase" class="form-label">{{ $t('pin.otp_passphrase') }}</label>
            <input
              id="otp-passphrase"
              v-model="otpPassphrase"
              type="password"
              class="form-control"
              minlength="4"
              autocomplete="off"
              :placeholder="$t('pin.otp_passphrase_placeholder')"
              required
            />
            <div class="form-text">{{ $t('pin.otp_passphrase_desc') }}</div>
          </div>
          <div class="mb-3">
            <label for="otp-device-name" class="form-label">{{ $t('pin.device_name') }}</label>
            <input
              id="otp-device-name"
              v-model="otpDeviceName"
              type="text"
              class="form-control"
              :placeholder="$t('pin.device_name')"
            />
          </div>
          <button id="otp-generate" type="submit" class="btn btn-primary" :disabled="otpBusy || otpPassphrase.length < 4">
            <key-round :size="18" class="icon"></key-round>
            {{ $t('pin.generate_pin') }}
          </button>
        </form>
        <div v-if="otp" class="otp-result mt-3 text-center" role="status">
          <div class="visually-hidden">{{ $t('pin.otp_code_label') }}</div>
          <div id="otp-code" class="otp-code display-5 font-monospace">{{ otp }}</div>
          <div class="form-text">{{ $t('pin.otp_valid_for', { seconds: otpRemaining }) }}</div>
        </div>
        <div v-if="otpStatus" :class="`alert alert-${otpStatus.type} mt-3 mb-0`" role="alert">{{ otpStatus.message }}</div>
      </div>
    </div>
  </div>
</template>

<script>
  import Navbar from './Navbar.vue'
  import * as fetchUtils from './fetch_utils'

/**
 * Read an optional export from the fetch utility module.
 *
 * @param {string} name Export name.
 * @returns {*} Export value, or undefined when unavailable.
 */
function fetchUtilityExport(name) {
  try {
    return fetchUtils[name]
  } catch {
    return undefined
  }
}

/**
 * Send an API request with the shared CSRF-aware helper when it is available.
 *
 * @param {string} url Request URL.
 * @param {RequestInit} [options] Fetch options.
 * @returns {Promise<Response>} Fetch response.
 */
function apiFetch(url, options) {
  let requestOptions = options
  const csrf = fetchUtilityExport('csrfHeader')
  if (csrf && typeof csrf === 'object') {
    requestOptions = { ...options, headers: { ...(options?.headers ?? {}), ...csrf } }
  }
  const csrfFetch = fetchUtilityExport('fetchWithCsrf')
  if (typeof csrfFetch === 'function') {
    return csrfFetch(url, requestOptions)
  }
  const baseFetch = fetchUtilityExport('apiFetch')
  if (typeof baseFetch === 'function') {
    return baseFetch(url, requestOptions)
  }
  return fetch(url, requestOptions)
}
  import {
    ChevronDown,
    ChevronUp,
    Forward,
    Hash,
    KeyRound,
    Monitor,
    UserRoundSearch,
    X,
  } from '@lucide/vue'

  export default {
    components: {
      Navbar,
      ChevronDown,
      ChevronUp,
      Forward,
      Hash,
      KeyRound,
      Monitor,
      UserRoundSearch,
      X,
    },
    inject: ['i18n'],
    data() {
      return {
        name: '',
        pendingPairings: [],
        pin: '',
        refreshTimer: null,
        selectedPairingId: '',
        status: null,
        showOtp: false,
        otpPassphrase: '',
        otpDeviceName: '',
        otp: '',
        otpRemaining: 0,
        otpExpiresAt: 0,
        otpBusy: false,
        otpStatus: null,
        otpTimer: null,
      };
    },
    mounted() {
      this.loadPendingPairings();
      this.refreshTimer = window.setInterval(() => this.loadPendingPairings(), 2000);
    },
    beforeUnmount() {
      window.clearInterval(this.refreshTimer);
      this.stopOtpTimer();
    },
    methods: {
      /**
       * Refresh the authenticated list of pairing requests awaiting approval.
       */
      async loadPendingPairings() {
        try {
          const response = await apiFetch('./api/pin', {method: 'GET'});
          if (!response.ok) {
            throw new Error(`HTTP ${response.status}`);
          }

          const body = await response.json();
          this.pendingPairings = body.pairings || [];
          if (!this.pendingPairings.some((pairing) => pairing.id === this.selectedPairingId)) {
            this.selectedPairingId = this.pendingPairings.length === 1 ? this.pendingPairings[0].id : '';
          }
        } catch (error) {
          console.error('Failed to load pending pairing requests', error);
          this.status = {type: 'danger', message: this.i18n.t('pin.load_failure')};
        }
      },

      /**
       * Apply the entered PIN only to the pairing request selected by the operator.
       */
      async registerDevice() {
        this.status = null;
        if (!this.selectedPairingId) {
          this.status = {type: 'danger', message: this.i18n.t('pin.select_pairing_required')};
          return;
        }

        const body = JSON.stringify({
          pairing_id: this.selectedPairingId,
          pin: this.pin,
          name: this.name,
        });
        const response = await apiFetch('./api/pin', {
          method: "POST",
          headers: {
            'Content-Type': 'application/json'
          },
          body,
        });
        const result = await response.json();
        if (result.status === true) {
          this.status = {type: 'success', message: this.i18n.t('pin.pair_success')};
          this.pin = '';
          this.name = '';
        } else {
          this.status = {type: 'danger', message: this.i18n.t('pin.pair_failure')};
        }
        await this.loadPendingPairings();
      },

      /**
       * Cancel the selected pending request without affecting other clients.
       */
      async cancelSelectedPairing() {
        if (!this.selectedPairingId) {
          return;
        }

        const response = await apiFetch('./api/pin', {
          method: 'DELETE',
          headers: {
            'Content-Type': 'application/json',
          },
          body: JSON.stringify({pairing_id: this.selectedPairingId}),
        });
        const result = await response.json();
        this.status = result.status === true
          ? {type: 'success', message: this.i18n.t('pin.cancel_success')}
          : {type: 'danger', message: this.i18n.t('pin.cancel_failure')};
        await this.loadPendingPairings();
      },

      /** Stop the active OTP countdown timer. */
      stopOtpTimer() {
        if (this.otpTimer !== null) {
          window.clearInterval(this.otpTimer);
          this.otpTimer = null;
        }
      },

      /** Update the remaining OTP validity and expire the displayed PIN. */
      updateOtpRemaining() {
        if (!this.otp) {
          this.stopOtpTimer();
          return;
        }
        const remaining = Math.max(0, Math.ceil((this.otpExpiresAt - Date.now()) / 1000));
        this.otpRemaining = remaining;
        if (remaining <= 0) {
          this.stopOtpTimer();
          this.otp = '';
          this.otpStatus = { type: 'warning', message: this.$t('pin.otp_expired') };
        }
      },

      /** Request a fresh 4-digit OTP valid for 180 seconds. */
      async requestOtp() {
        this.otpStatus = null;
        if (this.otpPassphrase.length < 4) {
          this.otpStatus = { type: 'danger', message: this.$t('pin.otp_passphrase_error') };
          return;
        }
        this.otpBusy = true;
        this.stopOtpTimer();
        try {
          const response = await apiFetch('./api/otp', {
            method: 'POST',
            headers: {
              'Content-Type': 'application/json',
            },
            body: JSON.stringify({
              passphrase: this.otpPassphrase,
              deviceName: this.otpDeviceName,
            }),
          });
          const result = await response.json();
          if (response.ok === false || result.status !== true || !result.otp) {
            throw new Error(result.error || this.$t('pin.otp_failure'));
          }
          this.otp = String(result.otp);
          this.otpExpiresAt = Date.now() + 180000;
          this.otpRemaining = 180;
          this.otpStatus = { type: 'success', message: this.$t('pin.otp_success') };
          this.otpTimer = window.setInterval(() => this.updateOtpRemaining(), 1000);
        } catch (error) {
          this.otp = '';
          this.otpRemaining = 0;
          this.otpStatus = { type: 'danger', message: error.message || this.$t('pin.otp_failure') };
        } finally {
          this.otpBusy = false;
        }
      },
    }
  }
</script>
