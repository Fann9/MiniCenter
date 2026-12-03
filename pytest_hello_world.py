# SPDX-License-Identifier: CC0-1.0

import pexpect
import pytest
from pytest_embedded_idf.dut import IdfDut
from pytest_embedded_idf.utils import idf_parametrize


@pytest.mark.generic
@idf_parametrize('target', ['esp32'], indirect=['target'])
def test_shared_i2c_sensors(dut: IdfDut) -> None:
    dut.expect('AHT20 ready at 0x38', timeout=10)
    dut.expect(r'BH1750 ready at 0x(?:23|5C)', timeout=10)
    if dut.app.sdkconfig.get('MINICENTER_UART_SENSOR_OUTPUT'):
        for _ in range(2):
            dut.expect(r'sensors:-?[0-9]+\.[0-9]{2},[0-9]+\.[0-9]{2},[0-9]+\.[0-9]{2}\r?\n', timeout=3)
    else:
        with pytest.raises(pexpect.TIMEOUT):
            dut.expect('sensors:', timeout=2)
