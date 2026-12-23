package org.alongscode.media;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.hardware.Camera;
import android.os.Bundle;
import android.view.Gravity;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import com.journeyapps.barcodescanner.BarcodeView;
import com.journeyapps.barcodescanner.CameraPreview;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;

/** Private camera surface. No third-party intent receiver gets a photo or a URI grant. */
@SuppressWarnings("deprecation")
public final class CameraActivity extends Activity implements SurfaceHolder.Callback {
    private SurfaceView surface;
    private BarcodeView scanner;
    private Button shutter;
    private Camera camera;
    private boolean resumed;
    private boolean saving;

    @Override protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        boolean scan = getIntent().getBooleanExtra("scan", false);
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        TextView title = new TextView(this);
        title.setGravity(Gravity.CENTER);
        title.setTextSize(18);
        title.setTextColor(Color.WHITE);
        title.setText(scan ? "将二维码或条码对准画面中央" : "拍摄照片");
        content.addView(title, -1, dp(56));
        if (scan) {
            scanner = new BarcodeView(this);
            scanner.addStateListener(new CameraPreview.StateListener() {
                public void previewSized() {}
                public void previewStarted() {}
                public void previewStopped() {}
                public void cameraClosed() {}
                public void cameraError(Exception error) { fail(); }
            });
            scanner.decodeSingle(code -> {
                setResult(RESULT_OK, new Intent().putExtra("text", code.getText()));
                finish();
            });
            content.addView(scanner, new LinearLayout.LayoutParams(-1, 0, 1));
        } else {
            surface = new SurfaceView(this);
            surface.getHolder().addCallback(this);
            FrameLayout preview = new FrameLayout(this);
            preview.addView(surface);
            content.addView(preview, new LinearLayout.LayoutParams(-1, 0, 1));
        }
        LinearLayout buttons = new LinearLayout(this);
        buttons.setGravity(Gravity.CENTER);
        Button cancel = new Button(this);
        cancel.setText("取消");
        cancel.setOnClickListener(v -> finish());
        buttons.addView(cancel, dp(128), dp(56));
        if (!scan) {
            shutter = new Button(this);
            shutter.setText("拍照");
            shutter.setEnabled(false);
            shutter.setOnClickListener(v -> capture());
            buttons.addView(shutter, dp(128), dp(56));
        }
        content.addView(buttons, -1, dp(84));
        setContentView(content);
    }

    private int dp(int units) { return Math.round(units * getResources().getDisplayMetrics().density); }

    @Override protected void onResume() {
        super.onResume();
        resumed = true;
        if (scanner != null) scanner.resume();
        else open();
    }

    @Override protected void onPause() {
        resumed = false;
        if (scanner != null) scanner.pause();
        release();
        super.onPause();
    }

    @Override public void surfaceCreated(SurfaceHolder holder) { open(); }
    @Override public void surfaceChanged(SurfaceHolder holder, int format, int w, int h) {}
    @Override public void surfaceDestroyed(SurfaceHolder holder) { release(); }

    private void open() {
        if (!resumed || saving || camera != null || !surface.getHolder().getSurface().isValid()) return;
        try {
            Camera.CameraInfo info = new Camera.CameraInfo();
            Camera.getCameraInfo(0, info);
            camera = Camera.open(0);
            int rotation = getWindowManager().getDefaultDisplay().getRotation() * 90;
            boolean front = info.facing == Camera.CameraInfo.CAMERA_FACING_FRONT;
            int degrees = (info.orientation + (front ? rotation : -rotation) + 360) % 360;
            camera.setDisplayOrientation(front ? (360 - degrees) % 360 : degrees);
            Camera.Parameters params = camera.getParameters();
            params.setRotation(degrees);
            camera.setParameters(params);
            Camera.Size size = params.getPreviewSize();
            int w = degrees % 180 == 0 ? size.width : size.height;
            int h = degrees % 180 == 0 ? size.height : size.width;
            float scale = Math.min((float) surface.getWidth() / w, (float) surface.getHeight() / h);
            surface.setLayoutParams(new FrameLayout.LayoutParams(Math.round(w * scale), Math.round(h * scale), Gravity.CENTER));
            camera.setPreviewDisplay(surface.getHolder());
            camera.startPreview();
            shutter.setEnabled(true);
        } catch (IOException | RuntimeException error) {
            release();
            fail();
        }
    }

    private void release() {
        if (camera == null) return;
        shutter.setEnabled(false);
        camera.release();
        camera = null;
    }

    private void capture() {
        if (camera == null || saving) return;
        shutter.setEnabled(false);
        try {
            camera.takePicture(null, null, (jpeg, device) -> {
                saving = true;
                release();
                Media.worker.execute(() -> save(jpeg));
            });
        } catch (RuntimeException error) {
            fail();
        }
    }

    private void save(byte[] jpeg) {
        try {
            if (jpeg == null || jpeg.length == 0) throw new IOException();
            File file = File.createTempFile("photo-", ".jpg", getCacheDir());
            try (FileOutputStream output = new FileOutputStream(file)) {
                output.write(jpeg);
            }
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed()) {
                    file.delete();
                    return;
                }
                setResult(RESULT_OK, new Intent().putExtra("path", file.getAbsolutePath()));
                finish();
            });
        } catch (IOException error) {
            runOnUiThread(this::fail);
        }
    }

    private void fail() {
        if (!isFinishing() && !isDestroyed()) {
            setResult(RESULT_FIRST_USER);
            finish();
        }
    }
}
