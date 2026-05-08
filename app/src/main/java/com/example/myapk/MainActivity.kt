package com.example.myapk

import android.Manifest
import android.content.Intent
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.view.MotionEvent
import android.view.View
import android.widget.ImageButton
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.yoimerdr.android.virtualjoystick.views.JoystickView
import java.util.Locale

class MainActivity : AppCompatActivity(), BluetoothController.Listener {

    private lateinit var btnRotate: ImageButton
    private lateinit var btnBluetooth: ImageButton
    private lateinit var btnTerminal: ImageButton
    private lateinit var btnControls: ImageButton
    private lateinit var panelExtraControls: View
    private lateinit var btnHorn: ImageButton
    private lateinit var btnLights: ImageButton
    private lateinit var joystickView: JoystickView
    private var encoderDebugPanel: ScrollView? = null
    private var tvEncoderDebug: TextView? = null

    private var isControlsMenuOpen = false
    private var areLightsOn = false
    private var lastDriveCommand: String? = null
    private var isEncoderStreamEnabled = false
    private val encoderDebugLines = ArrayDeque<String>()

    private val permissionLauncher =
        registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { permissions ->
            val allGranted = permissions.values.all { it }
            if (allGranted) {
                BluetoothController.showPairedDevices(this)
            } else {
                Toast.makeText(this, "Разрешения Bluetooth не выданы", Toast.LENGTH_LONG).show()
            }
        }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        
        // Устанавливаем ориентацию ДО setContentView
        requestedOrientation = OrientationManager.getScreenOrientation(this)
        
        setContentView(R.layout.activity_main)
        
        // Включаем полноэкранный режим с жестами
        enableImmersiveMode()

        btnRotate = findViewById(R.id.btnRotate)
        btnBluetooth = findViewById(R.id.btnBluetooth)
        btnTerminal = findViewById(R.id.btnTerminal)
        btnControls = findViewById(R.id.btnControls)
        panelExtraControls = findViewById(R.id.panelExtraControls)
        btnHorn = findViewById(R.id.btnHorn)
        btnLights = findViewById(R.id.btnLights)
        joystickView = findViewById(R.id.vJoystick)
        encoderDebugPanel = findViewById<ScrollView?>(R.id.encoderDebugPanel)
        tvEncoderDebug = findViewById<TextView?>(R.id.tvEncoderDebug)
        joystickView.setHoldInterval(70)

        BluetoothController.init(this)
        BluetoothController.setListener(this)

        if (!BluetoothController.isBluetoothSupported()) {
            Toast.makeText(this, "Bluetooth не поддерживается на этом устройстве", Toast.LENGTH_LONG).show()
            btnBluetooth.isEnabled = false
        }

        btnRotate.setOnClickListener {
            toggleOrientation()
        }

        btnBluetooth.setOnClickListener {
            checkPermissionsAndConnect()
        }

        btnTerminal.setOnClickListener {
            stopRobot(force = true)
            startActivity(Intent(this, TerminalActivity::class.java))
        }

        btnControls.setOnClickListener {
            toggleControlsMenu()
        }

        btnHorn.setOnTouchListener { _, event ->
            when (event.action) {
                MotionEvent.ACTION_DOWN -> {
                    setHornVisualState(true)
                    sendActionCommand("HORN_ON")
                    true
                }

                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    setHornVisualState(false)
                    sendActionCommand("HORN_OFF")
                    true
                }

                else -> false
            }
        }

        btnLights.setOnClickListener {
            areLightsOn = !areLightsOn
            updateLightsVisualState()
            sendActionCommand(if (areLightsOn) "LIGHTS_ON" else "LIGHTS_OFF")
        }

        joystickView.setMoveStartListener {
            sendJoystickDrive()
        }

        joystickView.setMoveListener {
            sendJoystickDrive()
        }

        joystickView.setMoveEndListener {
            stopRobot(force = true)
        }

        updateLightsVisualState()
        setHornVisualState(false)
        panelExtraControls.visibility = View.GONE
    }

    private fun toggleOrientation() {
        requestedOrientation = OrientationManager.toggleOrientation(this)
    }

    /**
     * Включает immersive full-screen mode.
     * Системные панели скрыты, но появляются при свайпе с краёв.
     */
    private fun enableImmersiveMode() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        
        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.hide(WindowInsetsCompat.Type.systemBars())
        controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            enableImmersiveMode()
        }
    }

    private fun toggleControlsMenu() {
        isControlsMenuOpen = !isControlsMenuOpen
        panelExtraControls.visibility = if (isControlsMenuOpen) View.VISIBLE else View.GONE
        btnControls.alpha = if (isControlsMenuOpen) 1.0f else 0.85f
    }

    private fun setHornVisualState(isActive: Boolean) {
        if (isActive) {
            btnHorn.setColorFilter(Color.parseColor("#F59E0B"))
            btnHorn.alpha = 1.0f
            btnHorn.scaleX = 0.92f
            btnHorn.scaleY = 0.92f
        } else {
            btnHorn.setColorFilter(getColor(R.color.text_primary))
            btnHorn.alpha = 0.9f
            btnHorn.scaleX = 1.0f
            btnHorn.scaleY = 1.0f
        }
    }

    private fun updateLightsVisualState() {
        if (areLightsOn) {
            btnLights.setBackgroundResource(R.drawable.bg_light_button_on)
            btnLights.setColorFilter(getColor(R.color.accent_yellow))
            btnLights.alpha = 1.0f
        } else {
            btnLights.setBackgroundResource(R.drawable.bg_round_icon_button)
            btnLights.setColorFilter(getColor(R.color.text_primary))
            btnLights.alpha = 0.95f
        }
    }

    private fun checkPermissionsAndConnect() {
        val permissionsToRequest = mutableListOf<String>()

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            permissionsToRequest.add(Manifest.permission.BLUETOOTH_CONNECT)
            permissionsToRequest.add(Manifest.permission.BLUETOOTH_SCAN)
        } else {
            permissionsToRequest.add(Manifest.permission.ACCESS_FINE_LOCATION)
        }

        permissionLauncher.launch(permissionsToRequest.toTypedArray())
    }

    private fun sendDriveCommand(command: String) {
        if (command == lastDriveCommand) {
            return
        }

        if (BluetoothController.sendMessage(command)) {
            lastDriveCommand = command
        } else {
            lastDriveCommand = null
        }
    }

    private fun sendJoystickDrive() {
        val joystickPosition = joystickView.ndcPosition
        val throttle = normalizeDriveInput(-joystickPosition.y)
        val steering = normalizeDriveInput(joystickPosition.x)

        if (throttle == 0f && steering == 0f) {
            stopRobot()
            return
        }

        val command = String.format(Locale.US, "DRIVE:%.2f:%.2f", throttle, steering)
        sendDriveCommand(command)
    }

    private fun normalizeDriveInput(value: Float): Float {
        val clamped = value.coerceIn(-1f, 1f)
        val magnitude = kotlin.math.abs(clamped)
        val deadzone = 0.08f

        if (magnitude <= deadzone) {
            return 0f
        }

        val scaled = (magnitude - deadzone) / (1f - deadzone)
        return if (clamped < 0f) -scaled else scaled
    }

    private fun sendActionCommand(command: String) {
        BluetoothController.sendMessage(command)
    }

    private fun stopRobot(force: Boolean = false) {
        if (!force && lastDriveCommand == "STOP") {
            return
        }

        if (BluetoothController.sendMessage("STOP")) {
            lastDriveCommand = "STOP"
        } else {
            lastDriveCommand = null
        }
    }

    override fun onResume() {
        super.onResume()
        BluetoothController.setListener(this)
        updateEncoderStreamState()
    }

    override fun onPause() {
        setEncoderStreamEnabled(false)
        stopRobot(force = true)
        super.onPause()
    }

    override fun onStatusChanged(statusText: String, color: Int) {
        btnBluetooth.setColorFilter(color)

        if (!BluetoothController.isConnected) {
            lastDriveCommand = null
            isEncoderStreamEnabled = false
        } else {
            updateEncoderStreamState()
        }
    }

    override fun onMessageReceived(message: String) {
        val encoderDebugView = tvEncoderDebug ?: return
        val payload = message.removePrefix("Arduino: ")

        if (!payload.startsWith("ENC ")) {
            return
        }

        appendEncoderDebugLine(encoderDebugView, payload.removePrefix("ENC "))
    }

    private fun updateEncoderStreamState() {
        setEncoderStreamEnabled(tvEncoderDebug != null)
    }

    private fun setEncoderStreamEnabled(enabled: Boolean) {
        if (!BluetoothController.isConnected) {
            isEncoderStreamEnabled = false
            return
        }

        if (enabled == isEncoderStreamEnabled) {
            return
        }

        if (BluetoothController.sendMessage(if (enabled) "ENC_STREAM_ON" else "ENC_STREAM_OFF")) {
            isEncoderStreamEnabled = enabled
        }
    }

    private fun appendEncoderDebugLine(encoderDebugView: TextView, line: String) {
        encoderDebugLines.addLast(line)

        while (encoderDebugLines.size > 12) {
            encoderDebugLines.removeFirst()
        }

        encoderDebugView.text = encoderDebugLines.joinToString(separator = "\n")
        encoderDebugPanel?.post {
            encoderDebugPanel?.fullScroll(ScrollView.FOCUS_DOWN)
        }
    }
}
