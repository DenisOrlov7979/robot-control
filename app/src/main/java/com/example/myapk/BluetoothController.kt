package com.example.myapk

import android.annotation.SuppressLint
import android.app.Activity
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothSocket
import android.content.Context
import android.graphics.Color
import android.widget.Toast
import androidx.appcompat.app.AlertDialog
import java.io.BufferedReader
import java.io.IOException
import java.io.InputStreamReader
import java.io.OutputStream
import java.util.UUID

object BluetoothController {

    interface Listener {
        fun onStatusChanged(statusText: String, color: Int)
        fun onMessageReceived(message: String)
    }

    private var bluetoothAdapter: BluetoothAdapter? = null
    private var bluetoothSocket: BluetoothSocket? = null
    private var outputStream: OutputStream? = null
    private var readThread: Thread? = null

    private var listener: Listener? = null

    private val sppUuid: UUID =
        UUID.fromString("00001101-0000-1000-8000-00805F9B34FB")

    var isConnected: Boolean = false
        private set

    fun init(context: Context) {
        if (bluetoothAdapter == null) {
            val bluetoothManager =
                context.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager
            bluetoothAdapter = bluetoothManager.adapter
        }
    }

    fun setListener(listener: Listener?) {
        this.listener = listener

        if (isConnected) {
            this.listener?.onStatusChanged(
                "Подключено",
                Color.parseColor("#008000")
            )
        } else {
            this.listener?.onStatusChanged(
                "Отключено",
                Color.RED
            )
        }
    }

    fun isBluetoothSupported(): Boolean {
        return bluetoothAdapter != null
    }

    @SuppressLint("MissingPermission")
    fun showPairedDevices(activity: Activity) {
        val adapter = bluetoothAdapter

        if (adapter == null) {
            Toast.makeText(activity, "Bluetooth недоступен", Toast.LENGTH_SHORT).show()
            return
        }

        if (!adapter.isEnabled) {
            Toast.makeText(activity, "Сначала включите Bluetooth на телефоне", Toast.LENGTH_LONG).show()
            return
        }

        val pairedDevices = adapter.bondedDevices
        if (pairedDevices.isEmpty()) {
            Toast.makeText(
                activity,
                "Нет сопряжённых устройств. Сначала выполните сопряжение HC-05/HC-06 в настройках телефона.",
                Toast.LENGTH_LONG
            ).show()
            return
        }

        val devicesList = pairedDevices.toList()
        val deviceNames = devicesList.map { device ->
            val name = device.name ?: "Без имени"
            "$name\n${device.address}"
        }.toTypedArray()

        AlertDialog.Builder(activity)
            .setTitle("Выберите Bluetooth-устройство")
            .setItems(deviceNames) { _, which ->
                connectToDevice(activity, devicesList[which])
            }
            .setNegativeButton("Отмена", null)
            .show()
    }

    @SuppressLint("MissingPermission")
    private fun connectToDevice(activity: Activity, device: BluetoothDevice) {
        disconnect()

        listener?.onStatusChanged("Подключение...", Color.parseColor("#FFA500"))
        listener?.onMessageReceived("Система: попытка подключения к ${device.name ?: device.address}")

        Thread {
            try {
                bluetoothAdapter?.cancelDiscovery()

                val socket = device.createRfcommSocketToServiceRecord(sppUuid)
                socket.connect()

                bluetoothSocket = socket
                outputStream = socket.outputStream
                isConnected = true

                activity.runOnUiThread {
                    listener?.onStatusChanged(
                        "Подключено: ${device.name ?: "устройство"}",
                        Color.parseColor("#008000")
                    )
                    Toast.makeText(activity, "Успешное подключение", Toast.LENGTH_SHORT).show()
                }

                startReading(activity)

            } catch (e: IOException) {
                e.printStackTrace()
                activity.runOnUiThread {
                    listener?.onStatusChanged("Ошибка подключения", Color.RED)
                    listener?.onMessageReceived("Система: не удалось подключиться. ${e.message}")
                    Toast.makeText(activity, "Ошибка подключения к устройству", Toast.LENGTH_LONG).show()
                }
                disconnect()
            }
        }.start()
    }

    private fun startReading(activity: Activity) {
        readThread = Thread {
            try {
                val reader = BufferedReader(InputStreamReader(bluetoothSocket?.inputStream))

                while (isConnected) {
                    val line = reader.readLine() ?: break
                    activity.runOnUiThread {
                        listener?.onMessageReceived("Arduino: $line")
                    }
                }
            } catch (e: IOException) {
                e.printStackTrace()
                activity.runOnUiThread {
                    listener?.onMessageReceived("Система: соединение потеряно")
                }
            } finally {
                activity.runOnUiThread {
                    listener?.onStatusChanged("Отключено", Color.RED)
                }
                disconnect()
            }
        }
        readThread?.start()
    }

    fun sendMessage(message: String): Boolean {
        if (!isConnected || outputStream == null) {
            return false
        }

        return try {
            outputStream?.write((message + "\n").toByteArray())
            outputStream?.flush()
            listener?.onMessageReceived("Вы: $message")
            true
        } catch (e: IOException) {
            e.printStackTrace()
            listener?.onMessageReceived("Система: ошибка отправки")
            listener?.onStatusChanged("Отключено", Color.RED)
            disconnect()
            false
        }
    }

    fun disconnect() {
        isConnected = false

        try {
            outputStream?.close()
        } catch (_: Exception) {
        }

        try {
            bluetoothSocket?.inputStream?.close()
        } catch (_: Exception) {
        }

        try {
            bluetoothSocket?.close()
        } catch (_: Exception) {
        }

        outputStream = null
        bluetoothSocket = null
    }
}