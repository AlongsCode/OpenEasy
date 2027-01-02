//! 串口结构体 ABI 大小与 v1..v4 属性序列化回归测试。

use crate::runtime::ui_common::PropWriter;

use super::props::SerialPortProps;
use super::ser_w32;

#[test]
fn serial_port_dcb_abi_and_wire_v1_to_v4_roundtrip() {
    assert_eq!(core::mem::size_of::<ser_w32::DCB>(), 28);
    assert_eq!(core::mem::size_of::<ser_w32::COMMTIMEOUTS>(), 20);
    assert_eq!(core::mem::size_of::<ser_w32::COMSTAT>(), 12);

    // v1 payload: ver + port, baud, databits, stopbits, parity, wait_timeout, auto_start, event_char
    let mut wr1 = PropWriter::new();
    wr1.write_u32(1);
    wr1.write_i32(3); // COM3
    wr1.write_i32(115200); // baud
    wr1.write_i32(8); // databits
    wr1.write_i32(1); // stopbits
    wr1.write_i32(2); // parity
    wr1.write_i32(500); // wait_timeout
    wr1.write_i32(1); // auto_start
    wr1.write_string("A");
    let mut p1 = SerialPortProps::default();
    unsafe {
        assert!(p1.load(wr1.bytes().as_ptr(), wr1.bytes().len() as i32));
    }
    assert_eq!(p1.port, 3);
    assert_eq!(p1.baud, 115200);
    assert_eq!(p1.databits, 8);
    assert_eq!(p1.stopbits, 1);
    assert_eq!(p1.parity, 2);
    assert_eq!(p1.wait_timeout, 500);
    assert_eq!(p1.auto_start, 1);
    assert_eq!(p1.event_char, "A");
    assert_eq!(p1.parity_scheme, 0);

    // v2 payload (adds parity_scheme)
    let mut wr2 = PropWriter::new();
    wr2.write_u32(2);
    wr2.write_i32(2);
    wr2.write_i32(38400);
    wr2.write_i32(7);
    wr2.write_i32(2);
    wr2.write_i32(1);
    wr2.write_i32(250);
    wr2.write_i32(0);
    wr2.write_string("B");
    wr2.write_i32(1); // parity_scheme
    let mut p2 = SerialPortProps::default();
    unsafe {
        assert!(p2.load(wr2.bytes().as_ptr(), wr2.bytes().len() as i32));
    }
    assert_eq!(p2.port, 2);
    assert_eq!(p2.baud, 38400);
    assert_eq!(p2.parity_scheme, 1);
    assert_eq!(p2.flow_ctrl, 0);

    // v3 payload (adds flow_ctrl)
    let mut wr3 = PropWriter::new();
    wr3.write_u32(3);
    wr3.write_i32(4);
    wr3.write_i32(57600);
    wr3.write_i32(8);
    wr3.write_i32(1);
    wr3.write_i32(0);
    wr3.write_i32(100);
    wr3.write_i32(0);
    wr3.write_string("");
    wr3.write_i32(0);
    wr3.write_i32(2); // flow_ctrl
    let mut p3 = SerialPortProps::default();
    unsafe {
        assert!(p3.load(wr3.bytes().as_ptr(), wr3.bytes().len() as i32));
    }
    assert_eq!(p3.flow_ctrl, 2);
    assert_eq!(p3.rts_flow_ctrl, 0);
    assert_eq!(p3.dtr_flow_ctrl, 0);

    // v4 full roundtrip via save()
    let p4 = SerialPortProps {
        port: 5,
        baud: 115200,
        databits: 7,
        stopbits: 2,
        parity: 3,
        event_char: "\r".to_owned(),
        wait_timeout: 250,
        auto_start: 1,
        parity_scheme: 1,
        flow_ctrl: 2,
        rts_flow_ctrl: 2,
        dtr_flow_ctrl: 1,
    };
    let mut wr4 = PropWriter::new();
    p4.save(&mut wr4);
    let mut p4_rt = SerialPortProps::default();
    unsafe {
        assert!(p4_rt.load(wr4.bytes().as_ptr(), wr4.bytes().len() as i32));
    }
    assert_eq!(p4, p4_rt);
}
