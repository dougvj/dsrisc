set -e
pushd ./presentation
python compile_presentation.py
popd
#../assembler/as ./presentation.asm -o fw.bin
./emu 0x0:fw.bin:ro 0x20000000:RAM:rw 0x10000000:IBM_VGA_8x16.bin:ro 0x30000000:./presentation/presentation.bin:ro
