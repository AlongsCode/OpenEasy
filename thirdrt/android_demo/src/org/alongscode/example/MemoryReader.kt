package org.alongscode.example

import android.app.ActivityManager
import android.content.Context

class MemoryReader(context: Context) {
    private val manager = context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager

    fun read(): ActivityManager.MemoryInfo =
        ActivityManager.MemoryInfo().also { manager.getMemoryInfo(it) }
}
