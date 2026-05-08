package com.example.myapk

import android.os.Bundle
import android.widget.EditText
import android.widget.ImageButton
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat

class TerminalActivity : AppCompatActivity(), BluetoothController.Listener {

    private lateinit var btnBack: ImageButton
    private lateinit var tvStatus: TextView
    private lateinit var tvMessages: TextView
    private lateinit var etInput: EditText
    private lateinit var btnSend: ImageButton
    private lateinit var scrollViewMessages: ScrollView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        
        // Устанавливаем ориентацию ДО setContentView (синхронизация с MainActivity)
        requestedOrientation = OrientationManager.getScreenOrientation(this)
        
        setContentView(R.layout.activity_terminal)
        
        // Включаем полноэкранный режим с жестами
        enableImmersiveMode()

        btnBack = findViewById(R.id.btnBack)
        tvStatus = findViewById(R.id.tvStatus)
        tvMessages = findViewById(R.id.tvMessages)
        etInput = findViewById(R.id.etInput)
        btnSend = findViewById(R.id.btnSend)
        scrollViewMessages = findViewById(R.id.scrollViewMessages)

        BluetoothController.init(this)
        BluetoothController.setListener(this)

        btnBack.setOnClickListener {
            finish()
        }

        btnSend.setOnClickListener {
            val msg = etInput.text.toString().trim()
            if (msg.isEmpty()) {
                Toast.makeText(this, "Введите сообщение", Toast.LENGTH_SHORT).show()
            } else {
                val sent = BluetoothController.sendMessage(msg)
                if (sent) {
                    etInput.text.clear()
                } else {
                    Toast.makeText(this, "Нет подключения к Bluetooth-модулю", Toast.LENGTH_SHORT).show()
                }
            }
        }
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

    override fun onResume() {
        super.onResume()
        BluetoothController.setListener(this)

        if (BluetoothController.isConnected) {
            BluetoothController.sendMessage("STATUS")
        }
    }

    override fun onStatusChanged(statusText: String, color: Int) {
        tvStatus.text = "Статус: $statusText"
        tvStatus.setTextColor(color)
    }

    override fun onMessageReceived(message: String) {
        tvMessages.append("$message\n")
        scrollViewMessages.post {
            scrollViewMessages.fullScroll(ScrollView.FOCUS_DOWN)
        }
    }
}
