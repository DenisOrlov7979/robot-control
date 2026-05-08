package com.example.myapk

import android.content.Context
import android.content.pm.ActivityInfo

/**
 * Singleton для управления ориентацией экрана across all activities.
 * Гарантирует синхронизацию ориентации между MainActivity и TerminalActivity.
 */
object OrientationManager {

    private const val PREFS_NAME = "orientation_prefs"
    private const val KEY_IS_LANDSCAPE = "is_landscape"

    /**
     * Сохраняет текущую ориентацию в SharedPreferences
     */
    fun setLandscape(context: Context, isLandscape: Boolean) {
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            .edit()
            .putBoolean(KEY_IS_LANDSCAPE, isLandscape)
            .apply()
    }

    /**
     * Возвращает сохранённую ориентацию
     */
    fun isLandscape(context: Context): Boolean {
        return context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            .getBoolean(KEY_IS_LANDSCAPE, false)
    }

    /**
     * Возвращает соответствующий константу ActivityInfo для ориентации
     */
    fun getScreenOrientation(context: Context): Int {
        return if (isLandscape(context)) {
            ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
        } else {
            ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
        }
    }

    /**
     * Переключает ориентацию и сохраняет новое состояние
     */
    fun toggleOrientation(context: Context): Int {
        val newIsLandscape = !isLandscape(context)
        setLandscape(context, newIsLandscape)
        return getScreenOrientation(context)
    }
}
