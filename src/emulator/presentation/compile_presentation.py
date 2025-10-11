"""
This takes a text file referencing images and text and compiles it into a presentation format
for use with the dsrisc demo
"""
import os
from PIL import Image
import struct


class XY():
    def __init__(self, x, y):
        self.x = x
        self.y = y

    def emit(self, fp):
        print(f"{hex(fp.tell())}: Emitting xy")
        fp.write(struct.pack("<H", 0x1))  # XY command
        fp.write(struct.pack("<H", 4))  # Length of data
        fp.write(struct.pack("<H", self.x))
        fp.write(struct.pack("<H", self.y))

def fp_align(fp, align=4):
    pos = fp.tell()
    if pos % align != 0:
        fp.write(b'\x00' * (align - (pos % align)))

class Text():
    def __init__(self, text, x, y):
        self.text = text
        self.x = x
        self.y = y

    def emit(self, fp):
        # First, emit the XY command
        xy = XY(self.x, self.y)
        xy.emit(fp)
        encoded = self.text.encode('ibm437')
        buf = []
        buf.append(encoded)
        buf.append(b'\x00')
        print(f"{hex(fp.tell())}: Emitting text: {self.text}")
        fp.write(struct.pack("<H", 0x2))  # Text command
        fp.write(struct.pack("<H", len(b''.join(buf))))
        fp.write(b''.join(buf))
        fp_align(fp, 4)



class Img():
    def __init__(self, path, x, y, sizex=None, sizey=None):
        img = Image.open(path)
        img = img.convert("RGB")
        pal = img.quantize(colors=256, method=Image.LIBIMAGEQUANT)
        #pal = img.quantize(colors=256, method=Image.FASTOCTREE)
        if sizex and sizey is None:
            ratio = pal.width / pal.height
            sizey = int(sizex / ratio)
        if sizex and sizey:
            pal = pal.resize((sizex, sizey))
        #pal.save("" + os.path.basename(path) + ".debug.png")
        self.pal_img = pal
        self.x = x
        self.y = y

    def emit(self, fp):
        # First, emit the XY command
        xy = XY(self.x, self.y)
        xy.emit(fp)
        pal = self.pal_img
        pallete = pal.getpalette()
        # Convert the palette to an ARGB list
        rgba_palette = []
        for i in range(0, len(pallete), 3):
            r = pallete[i]
            g = pallete[i+1]
            b = pallete[i+2]
            rgba_palette.append(struct.pack("<I", (0x00 << 24) | (r << 16) | (g << 8) | b))
        print(f"{hex(fp.tell())}: Emitting image at {self.x},{self.y} with {len(rgba_palette)} colors")
        fp.write(struct.pack("<H", 0x3))  # Set Palette command
        fp.write(struct.pack("<H", len(b''.join(rgba_palette))))
        fp.write(b''.join(rgba_palette))
        fp_align(fp, 4)
        # Get the image data
        img_data = list(pal.getdata())
        # Go through each row
        width, height = pal.size
        rows = []
        for y in range(height):
            row = img_data[y*width:(y+1)*width]
            rows.append(row)
        for row in rows:
            # Generate rudimentary RLE
            rle = []
            count = 1
            last_pixel = row[0]
            for pixel in row[1:]:
                if pixel == last_pixel and count < 255:
                    count += 1
                else:
                    rle.append(struct.pack("<BB", count, last_pixel))
                    last_pixel = pixel
                    count = 1
            rle.append(struct.pack("<BB", count, last_pixel))
            rle_data = b''.join(rle)
            # See how large this is without RLE
            if len(rle_data) < width:
                # Use RLE
                #print(f"{hex(fp.tell())}: Emitting rle row with {len(rle)} entries")
                fp.write(struct.pack("<H", 0x5))
                fp.write(struct.pack("<H", len(rle_data)))
                fp.write(rle_data)
                fp_align(fp, 4)
            else:
                # Just write raw
                #print(f"{hex(fp.tell())}: Emitting raw row")
                fp.write(struct.pack("<H", 0x4))
                fp.write(struct.pack("<H", len(row)))
                fp.write(bytes(row))
                fp_align(fp, 4)


class Clear():
    def emit(self, fp):
        print(f"{hex(fp.tell())}: Emitting clear")
        fp.write(struct.pack("<H", 0x6))  # Clear command
        fp.write(struct.pack("<H", 0))  # No data

class Pause():
    def emit(self, fp):
        print(f"{hex(fp.tell())}: Emitting pause")
        fp.write(struct.pack("<H", 0x7))  # Pause command
        fp.write(struct.pack("<H", 0))  # No data

class Finished():
    def emit(self, fp):
        print(f"{hex(fp.tell())}: Emitting finished")
        fp.write(struct.pack("<H", 0x0))  # Finished command
        fp.write(struct.pack("<H", 0))  # No data

with open("presentation.txt", "r") as fp:
    lines = fp.readlines()
commands = []
count = 0
line_count = 0
for line in lines:
    count += 1
    try:
        line = line.strip()
        parts = line.split(" ")
        # Filter emtpy parts and trim whitespace
        parts = [p.strip() for p in parts if p.strip() != '']
        if len(parts) == 0:
            continue
        if parts[0] == "#":
            continue
        cmd = parts[0]
        cmd = cmd.upper()
        if cmd == "TEXT":
            x = int(parts[1])
            y = int(parts[2])
            text = " ".join(parts[3:])
            commands.append(Text(text, x, y))
        elif cmd == "LINE":
            text = " ".join(parts[1:])
            y = 32 * line_count
            # Split the text into multiple lines if needed
            if len(text) > 120:
                # Find a space to split on
                split_index = text.rfind(" ", 0, 120)
                if split_index == -1:
                    split_index = 120
                line_text = text[:split_index]
                rest_text = text[split_index:].strip()
                commands.append(Text(line_text, 0, y))
                line_count += 1
                y = 32 * line_count
                commands.append(Text(rest_text, 0, y))
                line_count += 1
            else:
                commands.append(Text(text, 0, y))
            line_count += 1
        elif cmd == "IMAGE":
            x = int(parts[1])
            y = int(parts[2])
            try:
                sizex = int(parts[3])
                path = " ".join(parts[4:])
            except:
                sizex = None
                path = " ".join(parts[3:])
            commands.append(Img(path, x, y, sizex=sizex))
        elif cmd == "CLEAR":
            line_count = 0
            commands.append(Clear())
        elif cmd == "PAUSE":
            commands.append(Pause())
        else:
            raise Exception(f"Unknown command {line}")
    except Exception as e:
        print(f"Error on line {count}: {line}")
        raise e

with open("presentation.bin", "wb") as fp:
    for command in commands:
        command.emit(fp)
    commands.append(Finished())

