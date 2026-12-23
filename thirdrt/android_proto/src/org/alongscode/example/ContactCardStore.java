package org.alongscode.example;

import android.content.Context;
import android.util.AtomicFile;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import org.alongscode.edk.*;
import org.alongscode.example.proto.CardSchema.Contact;

@易支持库(id = "android_proto", guid = "9131efebd15b401bb4b7589637097b03",
    name = "安卓名片库", major = 1, minor = 0,
    description = "以 Protocol Buffers 格式把名片保存在应用的私有目录中。")
@易类型(slot = 0, name = "名片")
public final class ContactCardStore {
    private static final Object fileLock = new Object();
    private Contact contact = Contact.getDefaultInstance();

    @易属性(slot = 0, name = "姓名")
    public synchronized String getName() { return contact.getName(); }

    @易属性(slot = 1, name = "姓名")
    public synchronized void setName(String name) {
        contact = contact.toBuilder().setName(name).build();
    }

    @易属性(slot = 2, name = "单位")
    public synchronized String getOrganization() { return contact.getOrganization(); }

    @易属性(slot = 3, name = "单位")
    public synchronized void setOrganization(String organization) {
        contact = contact.toBuilder().setOrganization(organization).build();
    }

    @易属性(slot = 4, name = "邮箱")
    public synchronized String getEmail() { return contact.getEmail(); }

    @易属性(slot = 5, name = "邮箱")
    public synchronized void setEmail(String email) {
        contact = contact.toBuilder().setEmail(email).build();
    }

    @易属性(slot = 6, name = "字节数", description = "当前名片序列化后的字节数。")
    public synchronized int size() { return contact.getSerializedSize(); }

    private static AtomicFile storage(Context app) {
        return new AtomicFile(new File(app.getFilesDir(), "contact.pb"));
    }

    @易命令(slot = 7, name = "保存", description = "保存到 contact.pb，未填写姓名或写入失败时返回假。")
    public synchronized boolean save(@应用上下文 Context app) {
        if (contact.getName().trim().isEmpty()) return false;
        synchronized (fileLock) {
            AtomicFile file = storage(app);
            FileOutputStream out = null;
            try {
                out = file.startWrite();
                contact.writeTo(out);
                file.finishWrite(out);
                return true;
            } catch (IOException e) {
                if (out != null) file.failWrite(out);
                return false;
            }
        }
    }

    @易命令(slot = 8, name = "读取", description = "恢复上次保存的名片，读取失败时保留当前内容并返回假。")
    public synchronized boolean load(@应用上下文 Context app) {
        synchronized (fileLock) {
            try (FileInputStream in = storage(app).openRead()) {
                Contact stored = Contact.parseFrom(in);
                if (stored.getName().trim().isEmpty()) return false;
                contact = stored;
                return true;
            } catch (IOException e) {
                return false;
            }
        }
    }
}
