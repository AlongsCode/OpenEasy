use edk::abi::*;
use edk::marshal::{bin_to_slice, IntoRet, RetMeta};
use std::ffi::{c_void, CStr};

extern "C" {
    fn malloc(bytes: usize) -> *mut c_void;
    fn free(buffer: *mut c_void);
}

unsafe extern "system" fn host(msg: NotifySys, p1: NotifyParam, _: NotifyParam) -> NotifyRet {
    if msg == NotifySys::NRS_MALLOC {
        malloc(p1) as NotifyRet
    } else {
        0
    }
}

fn slot<T: IntoRet + RetMeta>(value: T) -> MDataInf {
    let mut result = MDataInf::zeroed();
    result.dt_data_type = T::RET_TYPE;
    unsafe { value.into_ret(&mut result) };
    result
}

fn receiver(record: &mut [usize; 2]) -> MDataInf {
    MDataInf {
        dt_data_type: 0x0001_0001,
        value: MDataValue { compound_data: record.as_mut_ptr().cast() },
    }
}

fn call(id: usize, args: &mut [MDataInf]) -> MDataInf {
    let mut ret = MDataInf::zeroed();
    unsafe { (crate::commands::COMMANDS[id].func)(&mut ret, args.len() as i32, args.as_mut_ptr()) };
    ret
}

#[test]
fn bmp_round_trip_through_edk() {
    edk::host::set_notify_sys(Some(host));
    assert_eq!(crate::commands::COMMANDS.len(), 35);
    let mut original = [0; 2];
    let original_arg = receiver(&mut original);
    let mut result = [0; 2];
    let result_arg = receiver(&mut result);
    call(0, &mut [original_arg]);
    call(0, &mut [result_arg]);

    for depth in [1i16, 4, 8, 16, 24, 32] {
        unsafe {
            assert_ne!({ call(10, &mut [original_arg, slot(3i32), slot(2i32), slot(depth)]).value.bool_val }, 0);
            assert_eq!({ call(7, &mut [original_arg]).value.int_val }, 3);
            assert_eq!({ call(8, &mut [original_arg]).value.int_val }, 2);
            assert_eq!({ call(9, &mut [original_arg]).value.short_val }, depth);
            if depth < 16 {
                let palette = call(11, &mut [original_arg]);
                let count = (*palette.value.ary_data.cast::<i32>().add(1)) as usize;
                assert_eq!(count, 1usize << depth);
                free(palette.value.ary_data);
            } else {
                assert_ne!({ call(17, &mut [original_arg, slot(2i32), slot(0i32), slot(255i32)]).value.bool_val }, 0);
                assert_eq!({ call(13, &mut [original_arg, slot(2i32), slot(0i32)]).value.int_val }, 255);
                assert_eq!({ call(13, &mut [original_arg, slot(2i32), slot(1i32)]).value.int_val }, 0);
            }
            let encoded = call(6, &mut [original_arg]);
            let bytes = bin_to_slice(encoded.value.bin_ptr);
            assert_eq!(&bytes[..2], b"BM");
            assert_ne!({ call(5, &mut [result_arg, encoded]).value.bool_val }, 0);
            free(encoded.value.bin_ptr.cast());
            assert_eq!({ call(9, &mut [result_arg]).value.short_val }, depth);
        }
    }

    unsafe {
        // The global command converts BMP bytes with no DC, and accepts the legacy slot.
        let input = call(6, &mut [original_arg]);
        for depth in [1u8, 4, 8, 16, 24, 32] {
            let converted = call(34, &mut [MDataInf::zeroed(), input, slot(depth)]);
            let old_call = call(34, &mut [slot(123i32), input, slot(depth)]);
            let bytes = bin_to_slice(converted.value.bin_ptr);
            assert_eq!(bytes, bin_to_slice(old_call.value.bin_ptr));
            assert_ne!({ call(5, &mut [result_arg, converted]).value.bool_val }, 0);
            assert_eq!({ call(9, &mut [result_arg]).value.short_val }, i16::from(depth));
            assert_eq!({ call(13, &mut [result_arg, slot(2i32), slot(0i32)]).value.int_val }, 255);
            free(converted.value.bin_ptr.cast());
            free(old_call.value.bin_ptr.cast());
        }
        let invalid = call(34, &mut [MDataInf::zeroed(), input, slot(3u8)]);
        assert!(bin_to_slice(invalid.value.bin_ptr).is_empty());
        free(invalid.value.bin_ptr.cast());
        free(input.value.bin_ptr.cast());

        // A one-bit destination uses monochrome when the source has more than two colors.
        call(17, &mut [original_arg, slot(0i32), slot(0i32), slot(0x00ff_ffffi32)]);
        let input = call(6, &mut [original_arg]);
        let converted = call(34, &mut [MDataInf::zeroed(), input, slot(1u8)]);
        assert_ne!({ call(5, &mut [result_arg, converted]).value.bool_val }, 0);
        assert_eq!({ call(13, &mut [result_arg, slot(0i32), slot(0i32)]).value.int_val }, 0x00ff_ffff);
        assert_eq!({ call(13, &mut [result_arg, slot(2i32), slot(0i32)]).value.int_val }, 0);
        free(converted.value.bin_ptr.cast());
        free(input.value.bin_ptr.cast());
    }

    call(1, &mut [result_arg]);
    call(2, &mut [result_arg, original_arg]);
    unsafe {
        assert_ne!({ call(17, &mut [result_arg, slot(2i32), slot(0i32), slot(0i32)]).value.bool_val }, 0);
        assert_eq!({ call(13, &mut [original_arg, slot(2i32), slot(0i32)]).value.int_val }, 255);
        assert_eq!({ call(13, &mut [result_arg, slot(2i32), slot(0i32)]).value.int_val }, 0);
        let invalid = slot(&b"BM"[..]);
        assert_eq!({ call(5, &mut [result_arg, invalid]).value.bool_val }, 0);
        free(invalid.value.bin_ptr.cast());
        let error = call(3, &mut [result_arg]).value.text_ptr;
        assert!(!CStr::from_ptr(error).to_bytes().is_empty());
        free(error.cast());
        assert_eq!({ call(7, &mut [result_arg]).value.int_val }, 3);
    }
    call(1, &mut [original_arg]);
    call(1, &mut [result_arg]);
    assert_eq!(original[0], 0);
    assert_eq!(result[0], 0);
    transformations_and_deprecated_slots();
    edk::host::set_notify_sys(None);
}

fn transformations_and_deprecated_slots() {
    let mut source = [0; 2];
    let source = receiver(&mut source);
    let mut target = [0; 2];
    let target = receiver(&mut target);
    let red = 0x0000_00ff;
    let green = 0x0000_ff00;
    let blue = 0x00ff_0000;

    unsafe {
        let pixel = |object, x, y| call(13, &mut [object, slot(x), slot(y)]).value.int_val;
        let delete_result = |object: MDataInf| {
            call(1, &mut [object]);
            free(object.value.compound_data);
        };
        let ok = |result: MDataInf| result.value.bool_val != 0;
        call(0, &mut [source]);
        call(0, &mut [target]);
        assert!(ok(call(10, &mut [source, slot(3i32), slot(2i32), slot(32i16)])));
        assert!(ok(call(17, &mut [source, slot(0i32), slot(0i32), slot(red)])));
        assert!(ok(call(17, &mut [source, slot(2i32), slot(1i32), slot(blue)])));

        let converted = call(21, &mut [source, slot(8i16)]);
        assert_eq!({ call(9, &mut [converted]).value.short_val }, 8);
        assert_eq!(pixel(converted, 2, 1), blue);
        delete_result(converted);

        let clockwise = call(24, &mut [source]);
        assert_eq!({ call(7, &mut [clockwise]).value.int_val }, 2);
        assert_eq!({ call(8, &mut [clockwise]).value.int_val }, 3);
        assert_eq!(pixel(clockwise, 1, 0), red);
        assert_eq!(pixel(clockwise, 0, 2), blue);
        delete_result(clockwise);

        let counterclockwise = call(24, &mut [source, slot(false)]);
        assert_eq!(pixel(counterclockwise, 0, 2), red);
        assert_eq!(pixel(counterclockwise, 1, 0), blue);
        delete_result(counterclockwise);

        let mirrored = call(25, &mut [source, slot(true), slot(false)]);
        assert_eq!(pixel(mirrored, 2, 0), red);
        assert_eq!(pixel(mirrored, 0, 1), blue);
        delete_result(mirrored);

        let rotated = call(28, &mut [source, slot(45.0f32), slot(green)]);
        assert_eq!({ call(7, &mut [rotated]).value.int_val }, 4);
        assert_eq!({ call(8, &mut [rotated]).value.int_val }, 4);
        assert_eq!(pixel(rotated, 0, 0), green);
        delete_result(rotated);

        let invalid = call(28, &mut [source, slot(f32::NAN), slot(green)]);
        assert!(ok(call(16, &mut [invalid])));
        let error = call(3, &mut [source]).value.text_ptr;
        assert!(!CStr::from_ptr(error).to_bytes().is_empty());
        free(error.cast());
        delete_result(invalid);

        assert!(ok(call(10, &mut [target, slot(3i32), slot(2i32), slot(24i16), slot(green)])));
        assert!(ok(call(22, &mut [
            source, slot(0i32), slot(0i32), slot(2i32), slot(1i32),
            target, slot(0i32), slot(1i32), slot(0i32),
        ])));
        assert_eq!(pixel(target, 0, 1), red);
        assert_eq!(pixel(target, 1, 1), green);
        assert!(!ok(call(22, &mut [
            source, slot(0i32), slot(0i32), slot(2i32), slot(1i32),
            target, slot(2i32), slot(1i32),
        ])));
        assert_eq!(pixel(target, 2, 1), green);
        assert!(ok(call(22, &mut [
            source, slot(0i32), slot(0i32), slot(2i32), slot(1i32),
            MDataInf::zeroed(), slot(1i32), slot(0i32),
        ])));
        assert_eq!(pixel(source, 1, 0), red);
        assert_eq!(pixel(source, 2, 0), 0);

        for (id, name) in [
            (23, "废弃_取指针"),
            (26, "废弃_创建兼容位图"),
            (27, "废弃_从句柄创建"),
            (33, "废弃_映射文件"),
        ] {
            let info = crate::commands::COMMANDS[id].info;
            assert_eq!(CStr::from_ptr(info.name).to_str().unwrap(), name);
            assert!(info.state.contains(CommandState::HIDDEN));
            assert!(info.state.contains(CommandState::OS_WIN));
            assert!(!info.state.contains(CommandState::OS_LINUX));
            let retired = call(id, &mut [source]);
            assert_eq!({ retired.value.int_val }, 0);
            let error = call(3, &mut [source]).value.text_ptr;
            assert!(CStr::from_ptr(error).to_str().unwrap().contains("已废弃"));
            free(error.cast());
        }
        for id in [21, 22, 24, 25, 28] {
            let state = crate::commands::COMMANDS[id].info.state;
            assert!(state.contains(CommandState::OS_WIN) && state.contains(CommandState::OS_LINUX));
        }
        call(1, &mut [source]);
        call(1, &mut [target]);
    }
}
