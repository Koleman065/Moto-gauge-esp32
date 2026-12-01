package com.motogauge

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.IBinder

/** Foreground service (type connectedDevice) that keeps the BLE link to the gauge alive. */
class GaugeService : Service() {
    private var ble: GaugeBle? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(
            NotificationChannel(CHANNEL, "Gauge link", NotificationManager.IMPORTANCE_LOW)
        )
        val notification = Notification.Builder(this, CHANNEL)
            .setContentTitle("Moto Gauge")
            .setContentText("Linked to your motorcycle gauge")
            .setSmallIcon(android.R.drawable.stat_sys_data_bluetooth)
            .setOngoing(true)
            .build()
        startForeground(1, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)

        val b = GaugeBle(this) { GaugeLink.handleCommand(it) }
        b.onIdleTimeout = { stopSelf() }
        ble = b
        GaugeLink.ble = b
        GaugeLink.lastNav?.let { b.sendNav(it) }
        GaugeLink.lastMusic?.let { b.sendMusic(it) }
        GaugeLink.lastIcon?.let { b.sendIcon(it) }
        b.start()
        GaugeLink.log("service started")
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int = START_STICKY

    override fun onDestroy() {
        ble?.stop()
        GaugeLink.ble = null
        GaugeLink.log("service stopped")
        super.onDestroy()
    }

    companion object {
        private const val CHANNEL = "gauge_link"
    }
}
