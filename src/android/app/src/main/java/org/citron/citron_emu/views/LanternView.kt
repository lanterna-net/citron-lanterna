// SPDX-FileCopyrightText: 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

package org.citron.citron_emu.views

import android.animation.ValueAnimator
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RadialGradient
import android.graphics.Shader
import android.os.SystemClock
import android.util.AttributeSet
import android.view.View
import kotlin.math.PI
import kotlin.math.sin

/** The Lanterna logo, drawn. Its flame is an ember until the player is signed in. */
class LanternView(context: Context, attrs: AttributeSet?) : View(context, attrs) {
    var target = EMBER
        set(value) {
            field = value
            invalidate()
        }

    private var light = 0f
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val night = Paint()
    private val glow = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        shader = RadialGradient(
            32f,
            38f,
            44f,
            Color.argb(140, 0xFF, 0xB5, 0x47),
            Color.argb(0, 0xFF, 0xB5, 0x47),
            Shader.TileMode.CLAMP
        )
    }
    private val shoulders = Path().apply {
        moveTo(24f, 17f)
        lineTo(40f, 17f)
        lineTo(37f, 12f)
        lineTo(27f, 12f)
        close()
    }
    private val flame = Path().apply {
        moveTo(32f, 24f)
        cubicTo(36.5f, 29.5f, 40f, 33f, 40f, 38.5f)
        cubicTo(40f, 43.2f, 36.4f, 46f, 32f, 46f)
        cubicTo(27.6f, 46f, 24f, 43.2f, 24f, 38.5f)
        cubicTo(24f, 34f, 27.5f, 30f, 32f, 24f)
    }
    private val core = Path().apply {
        moveTo(32f, 33f)
        cubicTo(34.2f, 35.6f, 35.6f, 37.4f, 35.6f, 39.8f)
        cubicTo(35.6f, 42f, 34f, 43.4f, 32f, 43.4f)
        cubicTo(30f, 43.4f, 28.4f, 42f, 28.4f, 39.8f)
        cubicTo(28.4f, 37.6f, 29.9f, 35.6f, 32f, 33f)
    }

    override fun onSizeChanged(width: Int, height: Int, oldWidth: Int, oldHeight: Int) {
        night.shader = LinearGradient(
            0f,
            0f,
            0f,
            height.toFloat(),
            Color.rgb(0x23, 0x2A, 0x5C),
            Color.rgb(0x0E, 0x12, 0x22),
            Shader.TileMode.CLAMP
        )
    }

    override fun onDraw(canvas: Canvas) {
        val animated = ValueAnimator.areAnimatorsEnabled()
        val t = if (animated) (SystemClock.uptimeMillis() % 3_600_000L) / 1000f else 0f
        light = if (animated) light + (target - light) * 0.08f else target

        canvas.drawRect(0f, 0f, width.toFloat(), height.toFloat(), night)
        // The logo lives in a 64x64 square.
        val scale = height / 78f
        canvas.translate(width / 2f - 32 * scale, height / 2f - 34 * scale + sin(t * 1.1f) * scale)
        canvas.scale(scale, scale)

        val flicker = 0.93f + 0.05f * sin(t * 7.3f) + 0.03f * sin(t * 12.7f + 1f)
        glow.alpha = (255 * (light * flicker).coerceIn(0f, 1f)).toInt()
        canvas.drawCircle(32f, 38f, 44f, glow)

        // Sparks: each one repeats its own climb, only while there is light.
        paint.style = Paint.Style.FILL
        for (i in 0 until 9) {
            val life = (t * (0.16f + 0.02f * (i % 4)) + i * 0.37f) % 1f
            paint.color = CREAM
            paint.alpha = (255 * sin(life * PI.toFloat()) * 0.8f * light).toInt().coerceIn(0, 255)
            canvas.drawCircle(
                32 + sin(i * 2.4f + t * 0.6f) * (10 + 2 * i),
                46 - life * 52,
                0.45f,
                paint
            )
        }

        paint.color = Color.argb(170, 0x1B, 0x21, 0x40)
        canvas.drawRoundRect(17f, 17f, 47f, 50f, 8f, 8f, paint)
        paint.color = AMBER
        canvas.drawPath(shoulders, paint)
        canvas.drawRoundRect(19f, 50f, 45f, 56f, 3f, 3f, paint)
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 3f
        canvas.drawCircle(32f, 7.5f, 4.5f, paint)
        canvas.drawRoundRect(17f, 17f, 47f, 50f, 8f, 8f, paint)

        // The flame stands on its base and grows with the light.
        val grow = 0.45f + 0.55f * light
        canvas.scale(grow * (2f - flicker), grow * flicker, 32f, 46f)
        paint.style = Paint.Style.FILL
        paint.alpha = (255 * (0.35f + 0.65f * light)).toInt().coerceIn(0, 255)
        canvas.drawPath(flame, paint)
        val alpha = paint.alpha
        paint.color = CREAM
        paint.alpha = alpha
        canvas.drawPath(core, paint)

        if (animated) {
            postInvalidateOnAnimation()
        }
    }

    companion object {
        const val EMBER = 0.25f // waiting for the player
        const val BUSY = 0.6f
        const val LIT = 1f

        private val AMBER = Color.rgb(0xFF, 0xB5, 0x47)
        private val CREAM = Color.rgb(0xFF, 0xE7, 0xB0)
    }
}
