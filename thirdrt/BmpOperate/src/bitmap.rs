use std::collections::HashMap;
use std::ops::Range;

pub type Result<T> = std::result::Result<T, &'static str>;

const FILE_HEADER: usize = 14;
const INFO_HEADER: usize = 40;

#[derive(Clone)]
pub struct Bitmap {
    bytes: Vec<u8>,
    width: usize,
    height: usize,
    top_down: bool,
    depth: u16,
    stride: usize,
    palette: Range<usize>,
    pixels: Range<usize>,
}

impl Bitmap {
    pub fn parse(bytes: Vec<u8>) -> Result<Self> {
        if bytes.len() < FILE_HEADER + INFO_HEADER || &bytes[..2] != b"BM" {
            return Err("无效的 BMP 文件头");
        }
        let header = read_u32(&bytes, 14) as usize;
        let palette_start = FILE_HEADER.checked_add(header).ok_or("BMP 头过大")?;
        let pixel_start = read_u32(&bytes, 10) as usize;
        if header < INFO_HEADER || palette_start > pixel_start || pixel_start > bytes.len() {
            return Err("BMP 数据偏移无效");
        }
        if read_u16(&bytes, 26) != 1 || read_u32(&bytes, 30) != 0 {
            return Err("仅支持未压缩的 BI_RGB 位图");
        }
        let width = read_u32(&bytes, 18) as i32;
        let signed_height = read_u32(&bytes, 22) as i32;
        let height = signed_height.checked_abs().ok_or("BMP 高度无效")?;
        let depth = read_u16(&bytes, 28);
        let (stride, pixel_size) = dimensions(width, height, depth)?;
        let pixel_end = pixel_start.checked_add(pixel_size).ok_or("BMP 点阵过大")?;
        if pixel_end > bytes.len() {
            return Err("BMP 像素点阵不完整");
        }
        let colors = if depth < 16 {
            let declared = read_u32(&bytes, 46) as usize;
            let capacity = 1usize << depth;
            if declared > capacity {
                return Err("BMP 颜色表过大");
            }
            if declared == 0 { capacity } else { declared }
        } else {
            0
        };
        let palette_end = palette_start.checked_add(colors * 4).ok_or("BMP 颜色表过大")?;
        if palette_end > pixel_start {
            return Err("BMP 颜色表不完整");
        }
        if bytes.len() > (i32::MAX as usize - 8) {
            return Err("BMP 超出字节集容量");
        }
        Ok(Self {
            bytes, width: width as usize, height: height as usize, top_down: signed_height < 0,
            depth, stride, palette: palette_start..palette_end, pixels: pixel_start..pixel_end,
        })
    }

    pub fn create(width: i32, height: i32, depth: i16, color: Option<i32>) -> Result<Self> {
        let depth = depth as u16;
        let (_, pixels) = dimensions(width, height, depth)?;
        let colors = if depth < 16 { 1usize << depth } else { 0 };
        let pixel_start = FILE_HEADER + INFO_HEADER + colors * 4;
        let size = pixel_start.checked_add(pixels).filter(|&n| n <= i32::MAX as usize - 8)
            .ok_or("BMP 超出字节集容量")?;
        let mut bytes = Vec::new();
        bytes.try_reserve_exact(size).map_err(|_| "无法分配位图内存")?;
        bytes.resize(size, 0);
        bytes[..2].copy_from_slice(b"BM");
        put_u32(&mut bytes, 2, size as u32);
        put_u32(&mut bytes, 10, pixel_start as u32);
        put_u32(&mut bytes, 14, INFO_HEADER as u32);
        put_u32(&mut bytes, 18, width as u32);
        put_u32(&mut bytes, 22, height as u32);
        bytes[26..28].copy_from_slice(&1u16.to_le_bytes());
        bytes[28..30].copy_from_slice(&depth.to_le_bytes());
        put_u32(&mut bytes, 34, pixels as u32);
        for (index, entry) in bytes[FILE_HEADER + INFO_HEADER..pixel_start].chunks_exact_mut(4).enumerate() {
            let shade = (index * 255 / (colors - 1)) as u8;
            entry[..3].fill(shade);
        }
        let mut bitmap = Self::parse(bytes)?;
        if let Some(color) = color {
            let index = bitmap.nearest_index(color);
            for y in 0..bitmap.height {
                let row = bitmap.pixels.start + y * bitmap.stride;
                for x in 0..bitmap.width {
                    bitmap.write_pixel(row, x, color, index);
                }
            }
        }
        Ok(bitmap)
    }

    pub fn convert_depth(&self, depth: i16) -> Result<Self> {
        if self.depth() == depth {
            return Ok(self.clone());
        }
        let mut output = Self::create(self.width(), self.height(), depth, None)?;
        output.set_resolution(38, self.resolution(38));
        output.set_resolution(42, self.resolution(42));
        if self.top_down {
            output.top_down = true;
            put_u32(&mut output.bytes, 22, (-self.height()) as u32);
        }

        let indexed = output.has_palette();
        let palette = if indexed {
            self.conversion_palette(depth, &mut output)?
        } else {
            None
        };
        for y in 0..self.height {
            let output_row = output.row(0, y as i32)?;
            for x in 0..self.width {
                let color = self.color(x as i32, y as i32)?;
                let index = match &palette {
                    Some(indices) => indices[&color],
                    None if indexed => quantize(depth, color),
                    None => 0,
                };
                output.write_pixel(output_row, x, color, index);
            }
        }
        Ok(output)
    }

    // Keep the original colors when they fit. Use a fixed RGB palette for larger sets.
    fn conversion_palette(&self, depth: i16, output: &mut Self) -> Result<Option<HashMap<i32, usize>>> {
        let capacity = 1usize << depth;
        let mut indices = HashMap::new();
        let mut colors = Vec::with_capacity(capacity);
        for y in 0..self.height {
            for x in 0..self.width {
                let color = self.color(x as i32, y as i32)?;
                if let std::collections::hash_map::Entry::Vacant(entry) = indices.entry(color) {
                    if colors.len() == capacity {
                        let colors: Vec<_> = (0..capacity).map(|index| palette_color(depth, index)).collect();
                        output.set_colors(&colors)?;
                        return Ok(None);
                    }
                    entry.insert(colors.len());
                    colors.push(color);
                }
            }
        }
        colors.resize(capacity, 0);
        output.set_colors(&colors)?;
        Ok(Some(indices))
    }

    pub fn into_bytes(self) -> Vec<u8> { self.bytes }

    pub fn bytes(&self) -> &[u8] { &self.bytes }
    pub fn width(&self) -> i32 { self.width as i32 }
    pub fn height(&self) -> i32 { self.height as i32 }
    pub fn depth(&self) -> i16 { self.depth as i16 }
    pub fn has_palette(&self) -> bool { !self.palette.is_empty() }
    pub fn bits(&self) -> &[u8] { &self.bytes[self.pixels.clone()] }

    pub fn set_bits(&mut self, bits: &[u8]) -> Result<()> {
        if bits.len() != self.pixels.len() {
            return Err("像素点阵长度与位图不符");
        }
        self.bytes[self.pixels.clone()].copy_from_slice(bits);
        Ok(())
    }

    pub fn colors(&self) -> Result<Vec<i32>> {
        if !self.has_palette() {
            return Err("位图未使用颜色表");
        }
        Ok(self.bytes[self.palette.clone()].chunks_exact(4).map(colorref).collect())
    }

    pub fn set_colors(&mut self, colors: &[i32]) -> Result<()> {
        if !self.has_palette() || colors.len() != self.palette.len() / 4 {
            return Err("颜色表长度与位图不符");
        }
        for (entry, &color) in self.bytes[self.palette.clone()].chunks_exact_mut(4).zip(colors) {
            entry[..3].copy_from_slice(&bgr(color));
        }
        Ok(())
    }

    pub fn resolution(&self, offset: usize) -> i32 { read_u32(&self.bytes, offset) as i32 }
    pub fn set_resolution(&mut self, offset: usize, value: i32) {
        put_u32(&mut self.bytes, offset, value as u32);
    }

    fn row(&self, x: i32, y: i32) -> Result<usize> {
        if x < 0 || y < 0 || x as usize >= self.width || y as usize >= self.height {
            return Err("像素坐标超出位图范围");
        }
        let y = if self.top_down { y as usize } else { self.height - 1 - y as usize };
        Ok(self.pixels.start + y * self.stride)
    }

    fn pixel_index(&self, row: usize, x: usize) -> usize {
        let depth = self.depth as usize;
        let bit = x * depth;
        let shift = 8 - depth - bit % 8;
        (usize::from(self.bytes[row + bit / 8]) >> shift) & ((1 << depth) - 1)
    }

    pub fn index(&self, x: i32, y: i32) -> Result<i32> {
        if !self.has_palette() {
            return Err("位图未使用颜色表");
        }
        Ok(self.pixel_index(self.row(x, y)?, x as usize) as i32)
    }

    pub fn set_index(&mut self, x: i32, y: i32, index: i32) -> Result<()> {
        if index < 0 || index as usize >= self.palette.len() / 4 {
            return Err("颜色索引超出颜色表范围");
        }
        let row = self.row(x, y)?;
        self.write_pixel(row, x as usize, 0, index as usize);
        Ok(())
    }

    pub fn color(&self, x: i32, y: i32) -> Result<i32> {
        let row = self.row(x, y)?;
        let x = x as usize;
        if self.has_palette() {
            let start = self.palette.start + self.pixel_index(row, x) * 4;
            if start >= self.palette.end {
                return Err("像素引用了不存在的颜色表项");
            }
            return Ok(colorref(&self.bytes[start..]));
        }
        let offset = row + x * (self.depth as usize / 8);
        if self.depth == 16 {
            let n = u32::from(read_u16(&self.bytes, offset));
            let expand = |shift: u32| ((n >> shift) & 31u32) * 255 / 31;
            return Ok((expand(10) | expand(5) << 8 | expand(0) << 16) as i32);
        }
        Ok(colorref(&self.bytes[offset..]))
    }

    pub fn set_color(&mut self, x: i32, y: i32, color: i32) -> Result<()> {
        let row = self.row(x, y)?;
        self.write_pixel(row, x as usize, color, self.nearest_index(color));
        Ok(())
    }

    /// Remap whole pixels without losing palette indices or the fourth byte of 32-bit pixels.
    fn remap(
        &self,
        width: i32,
        height: i32,
        background: i32,
        source: impl Fn(i32, i32) -> (i32, i32),
    ) -> Result<Self> {
        let mut output = Self::create(width, height, self.depth(), None)?;
        output.set_resolution(38, self.resolution(38));
        output.set_resolution(42, self.resolution(42));
        if self.has_palette() {
            output.palette.end = output.palette.start + self.palette.len();
            output.bytes[output.palette.clone()].copy_from_slice(&self.bytes[self.palette.clone()]);
            put_u32(&mut output.bytes, 46, (self.palette.len() / 4) as u32);
        }
        let background_index = output.nearest_index(background);
        for y in 0..height {
            let row = output.row(0, y)?;
            for x in 0..width {
                let (sx, sy) = source(x, y);
                if let Ok(source_row) = self.row(sx, sy) {
                    output.write_raw_pixel(row, x as usize, self.raw_pixel(source_row, sx as usize));
                } else {
                    output.write_pixel(row, x as usize, background, background_index);
                }
            }
        }
        Ok(output)
    }

    pub fn mirror(&self, horizontal: bool, vertical: bool) -> Result<Self> {
        let (width, height) = (self.width(), self.height());
        self.remap(width, height, 0, |x, y| {
            (if horizontal { width - 1 - x } else { x },
             if vertical { height - 1 - y } else { y })
        })
    }

    pub fn rotate90(&self, clockwise: bool) -> Result<Self> {
        let (width, height) = (self.width(), self.height());
        let mut output = self.remap(height, width, 0, |x, y| {
            if clockwise { (y, height - 1 - x) } else { (width - 1 - y, x) }
        })?;
        output.set_resolution(38, self.resolution(42));
        output.set_resolution(42, self.resolution(38));
        Ok(output)
    }

    pub fn rotate(&self, angle: f32, background: i32) -> Result<Self> {
        if !angle.is_finite() {
            return Err("旋转角度无效");
        }
        let angle = f64::from(angle).rem_euclid(360.0);
        match angle {
            0.0 | 360.0 => return Ok(self.clone()),
            90.0 => return self.rotate90(true),
            180.0 => return self.mirror(true, true),
            270.0 => return self.rotate90(false),
            _ => {}
        }
        let (sin, cos) = angle.to_radians().sin_cos();
        let (width, height) = (f64::from(self.width()), f64::from(self.height()));
        let draw_width = (width * cos.abs() + height * sin.abs()).ceil();
        let draw_height = (width * sin.abs() + height * cos.abs()).ceil();
        if draw_width > f64::from(i32::MAX) || draw_height > f64::from(i32::MAX) {
            return Err("旋转后的位图尺寸过大");
        }
        self.remap(draw_width as i32, draw_height as i32, background, |x, y| {
            let dx = f64::from(x) - (draw_width - 1.0) / 2.0;
            let dy = f64::from(y) - (draw_height - 1.0) / 2.0;
            let sx = cos * dx + sin * dy + (width - 1.0) / 2.0;
            let sy = -sin * dx + cos * dy + (height - 1.0) / 2.0;
            (sx.round() as i32, sy.round() as i32)
        })
    }

    fn check_rect(&self, left: i32, top: i32, width: i32, height: i32) -> Result<()> {
        if left < 0 || top < 0 || width <= 0 || height <= 0
            || width > self.width() - left || height > self.height() - top
        {
            return Err("复制矩形超出位图范围");
        }
        Ok(())
    }

    pub fn copy_rect(&self, left: i32, top: i32, width: i32, height: i32) -> Result<Self> {
        self.check_rect(left, top, width, height)?;
        self.remap(width, height, 0, |x, y| (left + x, top + y))
    }

    pub fn paste(&mut self, source: &Self, left: i32, top: i32, transparent: Option<i32>) -> Result<()> {
        let (width, height) = (source.width(), source.height());
        self.check_rect(left, top, width, height)?;
        let same_encoding = self.depth == source.depth
            && self.bytes[self.palette.clone()] == source.bytes[source.palette.clone()];
        let needs_color = !same_encoding || transparent.is_some();
        // With a short palette, validate all needed color indices before changing the destination.
        if needs_color && source.has_palette() {
            for y in 0..height {
                for x in 0..width {
                    source.color(x, y)?;
                }
            }
        }
        for y in 0..height {
            let row = self.row(left, top + y)?;
            let source_row = source.row(0, y)?;
            for x in 0..width {
                let color = if needs_color { source.color(x, y)? } else { 0 };
                if transparent.is_some_and(|value| value & 0x00ff_ffff == color) {
                    continue;
                }
                let target_x = (left + x) as usize;
                if same_encoding {
                    self.write_raw_pixel(row, target_x, source.raw_pixel(source_row, x as usize));
                } else {
                    self.write_pixel(row, target_x, color, self.nearest_index(color));
                }
            }
        }
        Ok(())
    }

    fn raw_pixel(&self, row: usize, x: usize) -> u32 {
        if self.depth < 16 {
            return self.pixel_index(row, x) as u32;
        }
        let width = self.depth as usize / 8;
        let offset = row + x * width;
        let mut value = [0; 4];
        value[..width].copy_from_slice(&self.bytes[offset..offset + width]);
        u32::from_le_bytes(value)
    }

    fn write_raw_pixel(&mut self, row: usize, x: usize, pixel: u32) {
        if self.depth < 16 {
            self.write_pixel(row, x, 0, pixel as usize);
        } else {
            let width = self.depth as usize / 8;
            let offset = row + x * width;
            self.bytes[offset..offset + width].copy_from_slice(&pixel.to_le_bytes()[..width]);
        }
    }

    fn nearest_index(&self, color: i32) -> usize {
        let wanted = bgr(color);
        self.bytes[self.palette.clone()].chunks_exact(4).enumerate()
            .min_by_key(|(_, entry)| {
                (0..3).map(|i| (i32::from(entry[i]) - i32::from(wanted[i])).pow(2)).sum::<i32>()
            }).map_or(0, |(index, _)| index)
    }

    fn write_pixel(&mut self, row: usize, x: usize, color: i32, index: usize) {
        let depth = self.depth as usize;
        let bit = x * depth;
        let offset = row + bit / 8;
        if depth < 16 {
            let shift = 8 - depth - bit % 8;
            let mask = ((1u8 << (depth - 1)) - 1) * 2 + 1;
            self.bytes[offset] = (self.bytes[offset] & !(mask << shift)) | ((index as u8) << shift);
        } else if depth == 16 {
            let [blue, green, red] = bgr(color).map(|value| u16::from(value >> 3));
            let pixel = blue | green << 5 | red << 10;
            self.bytes[offset..offset + 2].copy_from_slice(&pixel.to_le_bytes());
        } else {
            self.bytes[offset..offset + 3].copy_from_slice(&bgr(color));
        }
    }
}

fn dimensions(width: i32, height: i32, depth: u16) -> Result<(usize, usize)> {
    if width <= 0 || height <= 0 || !matches!(depth, 1 | 4 | 8 | 16 | 24 | 32) {
        return Err("位图尺寸或位深度无效");
    }
    let stride = (width as usize).checked_mul(depth as usize)
        .and_then(|bits| bits.div_ceil(32).checked_mul(4)).ok_or("BMP 行宽过大")?;
    let pixels = stride.checked_mul(height as usize).ok_or("BMP 点阵过大")?;
    Ok((stride, pixels))
}

fn read_u16(bytes: &[u8], offset: usize) -> u16 {
    u16::from_le_bytes(bytes[offset..offset + 2].try_into().unwrap())
}

fn read_u32(bytes: &[u8], offset: usize) -> u32 {
    u32::from_le_bytes(bytes[offset..offset + 4].try_into().unwrap())
}

fn put_u32(bytes: &mut [u8], offset: usize, value: u32) {
    bytes[offset..offset + 4].copy_from_slice(&value.to_le_bytes());
}

fn bgr(color: i32) -> [u8; 3] {
    let [red, green, blue, _] = color.to_le_bytes();
    [blue, green, red]
}

fn colorref(bgr: &[u8]) -> i32 {
    i32::from_le_bytes([bgr[2], bgr[1], bgr[0], 0])
}

fn quantize(depth: i16, color: i32) -> usize {
    let [red, green, blue, _] = color.to_le_bytes().map(usize::from);
    let scale = |channel, max| (channel * max + 127usize) / 255;
    match depth {
        1 => usize::from(red * 299 + green * 587 + blue * 114 >= 128_000),
        4 => (scale(red, 1) << 3) | (scale(green, 3) << 1) | scale(blue, 1),
        8 => (scale(red, 7) << 5) | (scale(green, 7) << 2) | scale(blue, 3),
        _ => unreachable!(),
    }
}

fn palette_color(depth: i16, index: usize) -> i32 {
    let scale = |value: usize, max: usize| ((value * 255 + max / 2) / max) as u8;
    let (red, green, blue) = match depth {
        1 => (scale(index, 1), scale(index, 1), scale(index, 1)),
        4 => (scale(index >> 3, 1), scale((index >> 1) & 3, 3), scale(index & 1, 1)),
        8 => (scale(index >> 5, 7), scale((index >> 2) & 7, 7), scale(index & 3, 3)),
        _ => unreachable!(),
    };
    i32::from_le_bytes([red, green, blue, 0])
}
