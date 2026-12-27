import QtQuick 2.0
import QtTest 1.1

WakkaTest
{
    function test_open() {
        compare(appRoot.stack.currentItem.title, "Error")
    }
}
