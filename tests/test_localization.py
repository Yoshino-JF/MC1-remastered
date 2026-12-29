import struct
import unittest
from localization.pack import translate, read_table, HERE, formats, actor_names, NAMES


def example():
    result=bytearray(39)
    for n in (88,471,636):
        names=b'a\0'*n
        values=b'\x01\x00x\0'*n
        result+=struct.pack('<II',len(names),2*n)+bytes(n*2)+names+values
    return bytes(result)


class LanguageTest(unittest.TestCase):
    def test_utf8_size_and_roundtrip(self):
        raw=example()
        self.assertEqual(translate(raw,{}),raw)
        table={'a' if n==1 else 'a#'+str(n):'中文' for n in range(1,1196)}
        result=translate(raw,table,complete=True)
        self.assertEqual(result.count(b'\x06\x00'+'中文'.encode()+b'\0'),1195)
        self.assertEqual(translate(result,{}),result)

    def test_reject_incomplete(self):
        with self.assertRaises((ValueError,IndexError)):
            translate(example()[:-1],{})

    def test_reject_unknown(self):
        with self.assertRaises(ValueError):
            translate(example(),{'typo':'错误'})

    def test_protect_format(self):
        with self.assertRaises(ValueError):
            translate(example().replace(b'x',b'%'),{'a':'错误'})

    def test_distinct_occurrences(self):
        raw=example()
        result=translate(raw,{'a':'甲','a#2':'乙'})
        self.assertEqual(result.count('甲'.encode()),1)
        self.assertEqual(result.count('乙'.encode()),1)
        self.assertEqual(result.count(b'\x01\x00x\0'),1193)
        with self.assertRaisesRegex(ValueError,'missing entry'):
            translate(raw,{'a':'甲'},complete=True)

    def test_format_order(self):
        self.assertEqual(formats(b'%s %i\n%v 75%'),formats('玩家%s得分%i\n版本%v 75%'.encode()))
        self.assertNotEqual(formats(b'%s %i'),formats(b'%i %s'))

    def test_campaign_text(self):
        table=read_table(HERE/'zh.tsv')
        self.assertIn('鬼地方',table['VFX_JONES_3'])
        self.assertIn('箭头',table['VFX_COMMAND_1b'])
        self.assertEqual(table['MP_STATUS_TEAM_CURRENT '],'你在%s')
        self.assertNotEqual(table['KILL_BLINDED_X5_NAME'],table['KILL_BLINDED_X5_NAME#2'])

    def test_actor_fields_and_internal_ids(self):
        def field(s):
            value=s.encode()
            return struct.pack('>III',100,56,len(value))+value+struct.pack('>I',5000)
        names=list(NAMES)+['Jones']*(59-len(NAMES))
        ids=b'M1Jones M1Vendette_01'
        def archive(values):
            records=[ids+field(k) for k in values]
            return struct.pack('>I',len(records))+b''.join(struct.pack('>I',len(r))+r for r in records)
        encoded=archive(names)
        self.assertEqual(actor_names(encoded),archive([NAMES[k] for k in names]))
        with self.assertRaises(ValueError):
            actor_names(encoded[:-1])

