import sys
data = open(sys.argv[1], 'rb').read()
assert data[:4] == bytes.fromhex('4f153d1d'), 'plugin is not an FSELF'
rows = (','.join('%d' % b for b in data[i:i+32]) + ',' for i in range(0, len(data), 32))
open(sys.argv[2], 'w').write('static const unsigned char kPlugin[] = {\n' + '\n'.join(rows) + '\n};\n')
