import unittest
from surface_profiles import generate


class Profiles(unittest.TestCase):
    def row(self, name='objects_un_cliff01_alb'):
        return dict(albedo_name=name, normal_hash='1'*16, roughness_candidate_hash='2'*16,
                    albedo_hash='3'*16, metal_candidate_hash='', occlusion_hash='')

    def test_only_unique_hd_maps(self):
        row = self.row()
        files = set(row.values())
        n, q = generate([row], files)
        self.assertGreater(float(n.split()[1]), 1.)
        self.assertLess(float(q.split()[1]), -1.)
        self.assertEqual(list(generate([row], set())), [])
        self.assertEqual(list(generate([row, row], files)), [])
        other = self.row('cm_uni_cap_00_alb')
        other['roughness_candidate_hash'] = '4'*16
        self.assertEqual(list(generate([row, other], files)), [q])

    def test_skip_sensitive_and_unknown_surfaces(self):
        for name in ['cm_uni_cap_00_alb', 'objects_un_wall_window_alb',
                     'objects_un_grass_cliff_alb', 'objects_un_parts_alb']:
            row = self.row(name)
            self.assertEqual(list(generate([row], set(row.values()))), [])


if __name__ == '__main__':
    unittest.main()
