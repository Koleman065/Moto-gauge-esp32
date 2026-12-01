package com.motogauge

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Handler
import android.os.Looper
import java.util.UUID

/**
 * BLE client for the gauge. Scans for the device named "MotoGauge", connects,
 * negotiates a big MTU, subscribes to the cmd characteristic and writes nav/music
 * JSON. Reconnects automatically. All state is touched on the main thread.
 */
@SuppressLint("MissingPermission")
class GaugeBle(private val ctx: Context, private val onCommand: (String) -> Unit) {

    companion object {
        val SERVICE: UUID = UUID.fromString("4d4f544f-0001-4e6f-8a11-6d6f746f6761")
        val NAV: UUID = UUID.fromString("4d4f544f-0002-4e6f-8a11-6d6f746f6761")
        val MUSIC: UUID = UUID.fromString("4d4f544f-0003-4e6f-8a11-6d6f746f6761")
        val CMD: UUID = UUID.fromString("4d4f544f-0004-4e6f-8a11-6d6f746f6761")
        val ICON: UUID = UUID.fromString("4d4f544f-0005-4e6f-8a11-6d6f746f6761")
        val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
        const val DEVICE_NAME = "MotoGauge"
        const val IDLE_STOP_MS = 10 * 60 * 1000L
    }

    private val main = Handler(Looper.getMainLooper())
    private val adapter: BluetoothAdapter? =
        (ctx.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager).adapter

    private var gatt: BluetoothGatt? = null
    private var navChar: BluetoothGattCharacteristic? = null
    private var musicChar: BluetoothGattCharacteristic? = null
    private var iconChar: BluetoothGattCharacteristic? = null

    private var running = false
    private var scanning = false
    private var ready = false
    private var busy = false
    private var discoveryStarted = false
    private var bondReceiver: BroadcastReceiver? = null
    private var inFlightKind = -1                 // 0 nav, 1 music, 2 icon chunk, 3 garage status
    private var inFlightData: ByteArray? = null
    private var writeToken = 0

    private var lastNav: ByteArray? = null
    private var lastMusic: ByteArray? = null
    private var pendingNav: ByteArray? = null
    private var pendingMusic: ByteArray? = null
    private val iconQueue = ArrayDeque<ByteArray>()
    private val statusQueue = ArrayDeque<ByteArray>()
    private var lastIconChunks: List<ByteArray>? = null

    /** Called after IDLE_STOP_MS without a connection so the service can shut itself down. */
    var onIdleTimeout: (() -> Unit)? = null

    private val idleStop = Runnable {
        GaugeLink.log("no gauge for ${IDLE_STOP_MS / 60000} min, stopping service")
        onIdleTimeout?.invoke()
    }

    @Volatile var status: String = "idle"
        private set

    // ---- public API ----------------------------------------------------------
    fun start() {
        main.post {
            running = true
            armIdleTimer()
            startScan()
        }
    }

    fun stop() {
        main.post {
            running = false
            main.removeCallbacks(idleStop)
            cancelBonding()
            stopScan()
            ready = false
            busy = false
            gatt?.let { it.disconnect(); it.close() }
            gatt = null
            status = "stopped"
        }
    }

    fun sendNav(json: String) {
        main.post {
            val b = json.toByteArray(Charsets.UTF_8)
            lastNav = b
            pendingNav = b
            pump()
        }
    }

    /** Sends the 64x64 alpha mask in chunks; null clears the icon on the gauge. */
    fun sendIcon(mask: ByteArray?) {
        main.post {
            val chunks: List<ByteArray> = if (mask == null) {
                listOf(byteArrayOf(0xFF.toByte()))
            } else {
                val per = 240
                val count = (mask.size + per - 1) / per
                (0 until count).map { i ->
                    val from = i * per
                    val to = minOf(mask.size, from + per)
                    byteArrayOf(i.toByte(), count.toByte()) + mask.copyOfRange(from, to)
                }
            }
            lastIconChunks = chunks
            iconQueue.clear()
            iconQueue.addAll(chunks)
            pump()
        }
    }

    /**
     * Short status line for the gauge's garage screen. Travels on the nav characteristic
     * as {"g":"text"}; the gauge tells it apart from a nav update by the "g" key.
     */
    fun sendGarageStatus(text: String) {
        main.post {
            if (!ready) return@post               // stale by the time a link comes back
            statusQueue.addLast(org.json.JSONObject().put("g", text).toString().toByteArray(Charsets.UTF_8))
            while (statusQueue.size > 4) statusQueue.removeFirst()
            pump()
        }
    }

    fun sendMusic(json: String) {
        main.post {
            val b = json.toByteArray(Charsets.UTF_8)
            lastMusic = b
            pendingMusic = b
            pump()
        }
    }

    // ---- scanning ------------------------------------------------------------
    private val scanCb = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            if (!scanning) return
            stopScan()
            connectOrBond(result.device)
        }

        override fun onScanFailed(errorCode: Int) {
            scanning = false
            status = "scan failed ($errorCode)"
            GaugeLink.log("BLE scan failed: $errorCode")
            retryLater()
        }
    }

    private fun startScan() {
        if (!running || scanning || gatt != null || bondReceiver != null) return
        val a = adapter
        if (a == null || !a.isEnabled) {
            status = "Bluetooth is off"
            retryLater()
            return
        }
        val scanner = a.bluetoothLeScanner ?: run { retryLater(); return }
        val filters = listOf(ScanFilter.Builder().setDeviceName(DEVICE_NAME).build())
        val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_BALANCED).build()
        scanner.startScan(filters, settings, scanCb)
        scanning = true
        status = "scanning for $DEVICE_NAME"
        GaugeLink.log("BLE scanning")
    }

    private fun stopScan() {
        if (scanning) {
            adapter?.bluetoothLeScanner?.stopScan(scanCb)
            scanning = false
        }
    }

    private fun armIdleTimer() {
        main.removeCallbacks(idleStop)
        main.postDelayed(idleStop, IDLE_STOP_MS)
    }

    private fun retryLater() {
        if (running) main.postDelayed({ startScan() }, 3000)
    }

    // ---- pairing -------------------------------------------------------------
    // The gauge only accepts writes over an encrypted, bonded link. The first time, the gauge
    // shows a 6-digit code and Android asks for it; afterwards the bond is reused silently.
    private val bondTimeout = Runnable {
        GaugeLink.log("BLE pairing timed out")
        status = "pairing timed out"
        cancelBonding()
        if (running) main.postDelayed({ startScan() }, 15000)
    }

    private fun connectOrBond(device: BluetoothDevice) {
        when (device.bondState) {
            BluetoothDevice.BOND_BONDED -> connect(device)
            BluetoothDevice.BOND_BONDING -> {
                status = "pairing: enter the code shown on the gauge"
                waitForBond(device)
            }
            else -> {
                status = "pairing: enter the code shown on the gauge"
                GaugeLink.log("BLE pairing started")
                waitForBond(device)
                if (!device.createBond()) {
                    GaugeLink.log("BLE createBond failed")
                    cancelBonding()
                    status = "pairing failed"
                    if (running) main.postDelayed({ startScan() }, 15000)
                }
            }
        }
    }

    private fun waitForBond(device: BluetoothDevice) {
        cancelBonding()
        val r = object : BroadcastReceiver() {
            override fun onReceive(c: Context, i: Intent) {
                val d = i.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE, BluetoothDevice::class.java)
                    ?: return
                if (d.address != device.address) return
                val state = i.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, BluetoothDevice.ERROR)
                val prev = i.getIntExtra(BluetoothDevice.EXTRA_PREVIOUS_BOND_STATE, BluetoothDevice.ERROR)
                if (state == BluetoothDevice.BOND_BONDED) {
                    main.post {
                        cancelBonding()
                        GaugeLink.log("BLE paired")
                        // short pause: connecting right after bonding is more reliable
                        main.postDelayed({ if (running && gatt == null) connect(device) }, 1000)
                    }
                } else if (state == BluetoothDevice.BOND_NONE && prev == BluetoothDevice.BOND_BONDING) {
                    main.post {
                        cancelBonding()
                        GaugeLink.log("BLE pairing failed (wrong code, refused, or cancelled)")
                        status = "pairing failed"
                        if (running) main.postDelayed({ startScan() }, 15000)
                    }
                }
            }
        }
        bondReceiver = r
        ctx.registerReceiver(
            r, IntentFilter(BluetoothDevice.ACTION_BOND_STATE_CHANGED), Context.RECEIVER_NOT_EXPORTED
        )
        main.postDelayed(bondTimeout, 90000)
    }

    private fun cancelBonding() {
        main.removeCallbacks(bondTimeout)
        bondReceiver?.let {
            try { ctx.unregisterReceiver(it) } catch (_: IllegalArgumentException) { }
        }
        bondReceiver = null
    }

    // ---- connection ----------------------------------------------------------
    private fun connect(device: BluetoothDevice) {
        status = "connecting"
        GaugeLink.log("BLE connecting to ${device.address}")
        gatt = device.connectGatt(ctx, false, gattCb, BluetoothDevice.TRANSPORT_LE)
    }

    private val gattCb = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, st: Int, newState: Int) {
            main.post {
                if (newState == BluetoothProfile.STATE_CONNECTED) {
                    status = "connected, negotiating"
                    discoveryStarted = false
                    g.requestMtu(247)
                } else {
                    onDisconnected(g, st)
                }
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, st: Int) {
            main.post {
                GaugeLink.log("BLE mtu=$mtu")
                // onMtuChanged can fire twice; starting discovery twice causes overlapping
                // GATT operations (status 133 / timeouts), so only do it once per connection.
                if (!discoveryStarted) {
                    discoveryStarted = true
                    g.discoverServices()
                }
            }
        }

        override fun onServicesDiscovered(g: BluetoothGatt, st: Int) {
            main.post { setupServices(g) }
        }

        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, st: Int) {
            main.post {
                if (d.uuid == CCCD) becomeReady()
            }
        }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, st: Int) {
            main.post {
                busy = false
                if (st != BluetoothGatt.GATT_SUCCESS) {
                    GaugeLink.log("BLE write failed: $st")
                    // 5 = insufficient authentication, 15 = insufficient encryption: the link wasn't
                    // encrypted yet. Put the data back and retry shortly.
                    if (st == 5 || st == 15) {
                        val data = inFlightData
                        if (data != null) when (inFlightKind) {
                            0 -> if (pendingNav == null) pendingNav = data
                            1 -> if (pendingMusic == null) pendingMusic = data
                            2 -> iconQueue.addFirst(data)
                            3 -> statusQueue.addFirst(data)
                        }
                        main.postDelayed({ pump() }, 1000)
                        return@post
                    }
                }
                pump()
            }
        }

        override fun onCharacteristicChanged(
            g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray,
        ) {
            if (c.uuid == CMD) {
                val s = String(value, Charsets.UTF_8).trim()
                main.post { onCommand(s) }
            }
        }
    }

    private fun onDisconnected(g: BluetoothGatt, st: Int) {
        GaugeLink.log("BLE disconnected (status $st)")
        ready = false
        busy = false
        discoveryStarted = false
        navChar = null
        musicChar = null
        iconChar = null
        iconQueue.clear()
        statusQueue.clear()
        g.close()
        if (g === gatt) gatt = null
        status = "disconnected"
        armIdleTimer()
        if (running) main.postDelayed({ startScan() }, 1500)
    }

    private fun setupServices(g: BluetoothGatt) {
        val svc = g.getService(SERVICE)
        val nav = svc?.getCharacteristic(NAV)
        val music = svc?.getCharacteristic(MUSIC)
        val cmd = svc?.getCharacteristic(CMD)
        if (svc == null || nav == null || music == null || cmd == null) {
            status = "gauge service not found"
            GaugeLink.log("BLE service/characteristics missing")
            g.disconnect()
            return
        }
        navChar = nav
        musicChar = music
        iconChar = svc.getCharacteristic(ICON)   // optional: absent on older firmware
        g.setCharacteristicNotification(cmd, true)
        val cccd = cmd.getDescriptor(CCCD)
        if (cccd == null) {
            becomeReady()
        } else {
            g.writeDescriptor(cccd, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
        }
    }

    private fun becomeReady() {
        ready = true
        status = "connected"
        main.removeCallbacks(idleStop)
        GaugeLink.log("BLE ready")
        // The gauge forgets everything on reconnect, so resend the latest state.
        pendingNav = lastNav
        pendingMusic = lastMusic
        lastIconChunks?.let { iconQueue.clear(); iconQueue.addAll(it) }
        pump()
    }

    // ---- write queue (one outstanding write at a time, latest value wins) -------
    private fun pump() {
        if (!ready || busy) return
        val g = gatt ?: return
        val garage = statusQueue.firstOrNull()
        if (garage != null) {
            if (write(g, navChar, garage, 3)) statusQueue.removeFirst()
            return
        }
        val nav = pendingNav
        if (nav != null) {
            if (write(g, navChar, nav, 0)) pendingNav = null
            return
        }
        val chunk = iconQueue.firstOrNull()
        if (chunk != null && iconChar != null) {
            if (write(g, iconChar, chunk, 2)) iconQueue.removeFirst()
            return
        }
        val music = pendingMusic
        if (music != null) {
            if (write(g, musicChar, music, 1)) pendingMusic = null
        }
    }

    private fun write(g: BluetoothGatt, c: BluetoothGattCharacteristic?, v: ByteArray, kind: Int): Boolean {
        if (c == null) return false
        val rc = g.writeCharacteristic(c, v, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT)
        if (rc != BluetoothStatusCodes.SUCCESS) {
            GaugeLink.log("BLE writeCharacteristic rc=$rc")
            return false
        }
        busy = true
        inFlightKind = kind
        inFlightData = v
        val token = ++writeToken
        main.postDelayed({
            if (busy && token == writeToken) {   // watchdog: callback never came back
                busy = false
                pump()
            }
        }, 3000)
        return true
    }
}
