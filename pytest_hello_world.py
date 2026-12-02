# SPDX-License-Identifier: CC0-1.0

import pytest
from pytest_embedded_idf.dut import IdfDut
from pytest_embedded_idf.utils import idf_parametrize


@pytest.mark.generic
@idf_parametrize('target', ['esp32'], indirect=['target'])
def test_bh1750_illuminance(dut: IdfDut) -> None:
    dut.expect(r'BH1750 ready at 0x(?:23|5C)', timeout=10)
    for _ in range(2):
        dut.expect(r'Illuminance: [0-9]+\.[0-9]{2} lx', timeout=3)
