# SPDX-License-Identifier: CC0-1.0

import pytest
from pytest_embedded_idf.dut import IdfDut
from pytest_embedded_idf.utils import idf_parametrize


@pytest.mark.generic
@idf_parametrize('target', ['esp32'], indirect=['target'])
def test_shared_i2c_sensors(dut: IdfDut) -> None:
    dut.expect('AHT20 ready at 0x38', timeout=10)
    dut.expect(r'BH1750 ready at 0x(?:23|5C)', timeout=10)
    for _ in range(2):
        dut.expect(r'Temperature: -?[0-9]+\.[0-9]{2} C, humidity: [0-9]+\.[0-9]{2} %RH', timeout=3)
        dut.expect(r'Illuminance: [0-9]+\.[0-9]{2} lx', timeout=3)
