package org.alongscode.example;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Bitmap;
import android.text.TextUtils;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import com.google.zxing.BarcodeFormat;
import com.google.zxing.EncodeHintType;
import com.google.zxing.WriterException;
import com.journeyapps.barcodescanner.BarcodeEncoder;
import java.util.Collections;
import org.alongscode.edk.*;

@易支持库(id = "android_qr", guid = "5d5a3f982c9d4da3b2797d869a763f14",
    name = "安卓二维码库", major = 1, minor = 0,
    description = "用 ZXing 将文本或网址生成二维码，在当前活动中显示。")
public final class QrCode {
    @主线程
    @易命令(slot = 0, name = "显示二维码", description = "显示可扫码的二维码，支持中文文本和网址。")
    public static void show(@当前活动 Activity activity, @易参数(name = "内容") String content) {
        if (content == null || content.trim().isEmpty()) {
            Toast.makeText(activity, "请输入文字或网址", Toast.LENGTH_SHORT).show();
            return;
        }
        DisplayMetrics metrics = activity.getResources().getDisplayMetrics();
        int width = Math.min(metrics.widthPixels, Math.round(360 * metrics.density));
        int size = Math.min(width - Math.round(64 * metrics.density), metrics.heightPixels / 2);
        Bitmap bitmap;
        try {
            bitmap = new BarcodeEncoder().encodeBitmap(content, BarcodeFormat.QR_CODE, size, size,
                    Collections.singletonMap(EncodeHintType.CHARACTER_SET, "UTF-8"));
        } catch (WriterException | IllegalArgumentException ex) {
            Toast.makeText(activity, "内容过长，请缩短后再试", Toast.LENGTH_SHORT).show();
            return;
        }

        LinearLayout view = new LinearLayout(activity);
        view.setOrientation(LinearLayout.VERTICAL);
        view.setGravity(Gravity.CENTER_HORIZONTAL);
        ImageView code = new ImageView(activity);
        code.setImageBitmap(bitmap);
        code.setContentDescription("二维码");
        view.addView(code, size, size);
        TextView caption = new TextView(activity);
        caption.setText(content);
        caption.setGravity(Gravity.CENTER);
        caption.setMaxLines(2);
        caption.setEllipsize(TextUtils.TruncateAt.END);
        view.addView(caption, size, LinearLayout.LayoutParams.WRAP_CONTENT);
        new AlertDialog.Builder(activity).setTitle("扫码查看内容").setView(view)
                .setPositiveButton("关闭", null).show();
    }
}
