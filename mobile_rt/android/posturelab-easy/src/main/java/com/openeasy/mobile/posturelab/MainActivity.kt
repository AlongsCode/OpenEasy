package com.openeasy.mobile.posturelab

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge

/**
 * OpenEasy Mobile PostureLab Host Activity.
 * All UI, reactive state, and business logic live in [GeneratedMobileApp].
 */
class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            GeneratedMobileApp()
        }
    }
}
