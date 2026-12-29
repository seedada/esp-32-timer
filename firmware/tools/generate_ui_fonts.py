"""功能：准备单文件 firmware.bin 内嵌的平滑字库（80/40.vlw + 精简中文 ui_zh.vlw）。

参数：可选 --source-dir <目录> 或环境变量 CLOCK_FONT_SOURCE_DIR，仅在需要从完整原厂 VLW
      重新裁剪字库时指定；默认直接校验并复用本目录 generated_fonts/ 中自带的预生成字库。
用法：python -X utf8 firmware/tools/generate_ui_fonts.py
      python -X utf8 firmware/tools/generate_ui_fonts.py --source-dir <原厂字库目录>
原因：使用汇编 .incbin 直接链接 VLW 至 .rodata，让 TFT_eSPI 零拷贝读取字形并脱离旧目录独立构建。
"""
import argparse
import os
import shutil
import struct
from pathlib import Path

REQUIRED_UI_CHARS = (
    ' !"#%&\'()*+,-./0123456789:;<=>?@'
    'ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_'
    'abcdefghijklmnopqrstuvwxyz|~'
    '°℃·—…、。，；：！？'
    '天气时钟待配网已连接联网离线热点运行未校时等待网络'
    '年月日星期一二三四五六日今明后天凌晨上午中午下午晚上'
    '室内室外环境气压湿度风力级微风东南西北偏转间偶有'
    '晴多云阴阵雨雷阵雨小雨中雨大雨暴雨大暴雨雨夹雪小雪中雪大雪暴雪雾霾沙尘浮尘扬沙大风冰雹'
    '浅色深色自动定时夜间白天亮度只读已挂载未插卡'
    '传感器未检测到正常异常状态版本预览模式启用'
    '未来三天预报源接入暂无数据'
    '温空气优良轻重污染冷热'
    '扫码连接开放热点手机相机打开或访问选择家庭保存重试同步刷新步骤正在'
    '本地北京上海广州深圳杭州成都南京武汉西安重庆天津苏州长沙郑州青岛厦门宁波'
    '福州合肥沈阳大连哈尔滨昆明兰州济南太原石家庄南昌贵阳海口乌鲁木齐'
    # 覆盖全国省会、直辖市、常见地级市与热门旅游城市汉字，避免用户手输城市在真机上缺字
    '唐山秦皇岛邯郸邢台保定张家口承德沧州廊坊衡水'
    '大同阳泉长治晋城朔州晋中运城忻州临汾吕梁'
    '呼和浩特包头乌海赤峰通辽鄂尔多斯呼伦贝尔巴彦淖尔乌兰察布'
    '鞍山抚顺本溪丹东锦州营口阜新辽阳盘锦铁岭朝阳葫芦岛'
    '长春吉林四平辽源通化白山松原白城延边'
    '齐齐哈尔鸡西鹤岗双鸭山大庆伊春佳木斯七台河牡丹江黑河绥化'
    '无锡徐州常州南通连云港淮安盐城扬州镇江泰州宿迁昆山江阴'
    '温州嘉兴湖州绍兴金华衢州舟山台州丽水义乌'
    '芜湖蚌埠淮南马鞍山淮北铜陵安庆黄山滁州阜阳宿州六安亳州池州宣城'
    '莆田三明泉州漳州南平龙岩宁德'
    '景德镇萍乡九江新余鹰潭赣州吉安宜春抚州上饶'
    '淄博枣庄东营烟台潍坊济宁泰安威海日照临沂德州聊城滨州菏泽'
    '开封洛阳平顶山安阳鹤壁新乡焦作濮阳许昌漯河三门峡南阳商丘信阳周口驻马店'
    '黄石十堰宜昌襄阳鄂州荆门孝感荆州黄冈咸宁随州恩施'
    '株洲湘潭衡阳邵阳岳阳常德张家界益阳郴州永州怀化娄底'
    '韶关珠海汕头佛山江门湛江茂名肇庆惠州梅州汕尾河源阳江清远东莞中山潮州揭阳云浮'
    '南宁柳州桂林梧州北海防城港钦州贵港玉林百色贺州河池来宾崇左'
    '三亚三沙儋州'
    '自贡攀枝花泸州德阳绵阳广元遂宁内江乐山南充眉山宜宾广安达州雅安巴中资阳'
    '六盘水遵义安顺毕节铜仁'
    '曲靖玉溪保山昭通丽江普洱临沧大理'
    '拉萨日喀则昌都林芝山南那曲阿里'
    '铜川宝鸡咸阳渭南延安汉中榆林安康商洛'
    '嘉峪关金昌白银天水武威张掖平凉酒泉庆阳定西陇南'
    '西宁海东银川石嘴山吴忠固原中卫克拉玛依吐鲁番哈密喀什'
    '香港澳门台北新北桃园台中台南高雄'
    '无'
)
# 天气接口返回的行政区名不在屏幕源码中，单扫字符串字面量会漏掉县区用字。
REQUIRED_UI_CHARS += (Path(__file__).resolve().parents[1] / 'generated_fonts/place_chars.txt').read_text(
    encoding='utf-8'
).strip()


def parse_and_validate_vlw(data: bytes, label: str) -> tuple[list[int], list[tuple[tuple[int, ...], bytes]], bytes]:
    """功能：解析并校验 VLW 文件头、字形索引及位图边界。"""
    if len(data) < 24:
        raise ValueError(f'VLW 文件过短：{label}')
    header = list(struct.unpack_from('>6i', data))
    count = header[0]
    if count <= 0 or 24 + count * 28 > len(data):
        raise ValueError(f'VLW 字形数量或索引区越界：{label} (count={count})')

    offset = 24 + count * 28
    glyphs: list[tuple[tuple[int, ...], bytes]] = []
    for idx in range(count):
        record = struct.unpack_from('>7i', data, 24 + idx * 28)
        _, height, width = record[:3]
        if height < 0 or width < 0 or offset + height * width > len(data):
            raise ValueError(f'VLW 位图越界：{label} glyph={idx}')
        bitmap = data[offset : offset + height * width]
        offset += height * width
        glyphs.append((record, bitmap))
    return header, glyphs, data[offset:]


def subset_vlw(source_path: Path, dest_path: Path, characters: str) -> tuple[int, list[str]]:
    """功能：从完整 youti.vlw 提取目标字符子集，并返回字形数与缺失字符列表。"""
    raw = source_path.read_bytes()
    header, glyphs, tail = parse_and_validate_vlw(raw, source_path.name)
    wanted = {ord(ch) for ch in characters if ch not in '\r\n'}
    selected = []
    found_codes = set()
    for record, bitmap in glyphs:
        code = record[0]
        if code in wanted:
            selected.append((record, bitmap))
            found_codes.add(code)

    missing = [chr(c) for c in sorted(wanted - found_codes) if c > 0x7F]
    header[0] = len(selected)
    out = (
        struct.pack('>6i', *header)
        + b''.join(struct.pack('>7i', *rec) for rec, _ in selected)
        + b''.join(bmp for _, bmp in selected)
        + tail
    )
    parse_and_validate_vlw(out, dest_path.name)
    dest_path.write_bytes(out)
    return len(selected), missing


def generate_ui_fonts(firmware_dir: Path | None = None, source_dir: Path | None = None) -> dict:
    """功能：按需从指定源目录生成字库，或在默认模式下直接校验并复用预生成的 generated_fonts/*.vlw。"""
    fw_dir = firmware_dir or Path(__file__).resolve().parents[1]
    env_source = os.environ.get('CLOCK_FONT_SOURCE_DIR', '').strip()
    resolved_source = source_dir or (Path(env_source) if env_source else None)
    out_dir = fw_dir / 'generated_fonts'
    out_dir.mkdir(parents=True, exist_ok=True)

    font_specs = [
        ('kFontClock80', 'font_80.vlw'),
        ('kFontSub40', 'font_40.vlw'),
        ('kFontUiZh', 'ui_zh.vlw'),
    ]

    # 清理不再使用的旧字库文件，避免被误纳入校验或镜像
    expected_names = {fname for _, fname in font_specs}
    for stale in out_dir.glob('*.vlw'):
        if stale.name not in expected_names:
            stale.unlink()

    if resolved_source is not None:
        if not resolved_source.is_dir():
            raise FileNotFoundError(f'指定的源字库目录不存在：{resolved_source}')
        for src_name, dst_name in [('80.vlw', 'font_80.vlw'), ('40.vlw', 'font_40.vlw')]:
            src = resolved_source / src_name
            if not src.is_file():
                raise FileNotFoundError(f'缺少原厂平滑字库：{src}')
            data = src.read_bytes()
            parse_and_validate_vlw(data, src_name)
            dst = out_dir / dst_name
            if not dst.exists() or dst.read_bytes() != data:
                shutil.copyfile(src, dst)

        youti = resolved_source / 'youti.vlw'
        if not youti.is_file():
            raise FileNotFoundError(f'缺少原厂中文字库：{youti}')
        zh_out = out_dir / 'ui_zh.vlw'
        zh_glyphs, missing = subset_vlw(youti, zh_out, REQUIRED_UI_CHARS)
        if missing:
            raise RuntimeError(f'ui_zh.vlw 在原厂字库中缺少必要字符：{"".join(missing)}')
        mode = 'regenerated'
    else:
        missing_files = [fname for _, fname in font_specs if not (out_dir / fname).is_file()]
        if missing_files:
            raise FileNotFoundError(
                f'generated_fonts/ 缺少预生成字库：{", ".join(missing_files)}。'
                '请恢复这些文件，或通过 --source-dir / CLOCK_FONT_SOURCE_DIR 指定含 80.vlw、40.vlw、youti.vlw 的目录。'
            )
        for _, fname in font_specs:
            parse_and_validate_vlw((out_dir / fname).read_bytes(), fname)

        _, zh_records, _ = parse_and_validate_vlw((out_dir / 'ui_zh.vlw').read_bytes(), 'ui_zh.vlw')
        existing_codes = {record[0] for record, _ in zh_records}
        wanted_codes = {ord(ch) for ch in REQUIRED_UI_CHARS if ch not in '\r\n'}
        missing = [chr(c) for c in sorted(wanted_codes - existing_codes) if c > 0x7F]
        if missing:
            raise RuntimeError(
                f'预生成 ui_zh.vlw 缺少必需字符：{"".join(missing)}。'
                '如需扩展字符集，请通过 --source-dir / CLOCK_FONT_SOURCE_DIR 指定完整 youti.vlw 重新裁剪。'
            )
        zh_glyphs = len(zh_records)
        mode = 'reused'

    sizes = {dst_name: (out_dir / dst_name).stat().st_size for _, dst_name in font_specs}

    lines = [
        '// 由 firmware/tools/generate_ui_fonts.py 自动生成，请勿手工修改。',
        '#include "ui/ui_fonts.h"',
        '',
        'extern "C" {',
    ]
    for sym, _ in font_specs:
        lines.append(f'extern const uint8_t {sym}_start[];')
    lines.append('}')
    lines.append('')

    for sym, fname in font_specs:
        # 使用纯 ASCII 文件名 + -Wa,-Igenerated_fonts，避免 MinGW 汇编器被中文路径阻断
        lines.extend([
            'asm(',
            '  ".section .rodata\\n"',
            '  ".balign 4\\n"',
            f'  ".global {sym}_start\\n"',
            f'  "{sym}_start:\\n"',
            f'  ".incbin \\"{fname}\\"\\n"',
            '  ".previous\\n"',
            ');',
            '',
        ])

    lines.append('namespace ui {')
    for sym, fname in font_specs:
        lines.append(f'const uint8_t* {sym}() {{ return {sym}_start; }}')
        lines.append(f'size_t {sym}Size() {{ return {sizes[fname]}U; }}')
    lines.extend(['}  // namespace ui', ''])

    table_cpp = fw_dir / 'src' / 'ui' / 'ui_fonts_table.cpp'
    table_cpp.parent.mkdir(parents=True, exist_ok=True)
    new_text = '\n'.join(lines)
    if not table_cpp.exists() or table_cpp.read_text(encoding='utf-8') != new_text:
        table_cpp.write_text(new_text, encoding='utf-8', newline='\n')

    total_bytes = sum(sizes.values())
    print(f'UI fonts ready ({mode}): zh_glyphs={zh_glyphs}, total={total_bytes} B ({sizes})')
    return {
        'mode': mode,
        'sizes': sizes,
        'zh_glyphs': zh_glyphs,
        'total_bytes': total_bytes,
        'missing': missing,
    }


def _main() -> None:
    parser = argparse.ArgumentParser(description='校验复用或从完整原厂 VLW 重新生成内嵌平滑字库')
    parser.add_argument('--source-dir', type=Path, default=None, help='包含 80.vlw、40.vlw、youti.vlw 的目录')
    args = parser.parse_args()
    generate_ui_fonts(source_dir=args.source_dir)


if __name__ == '__main__':
    _main()
