# Parameter Download failures

The majority of parameter download failures are caused by a communication link which is noisy and has a high loss rate.
The parameter protocol has retry logic for such a case and it does not give up: the missing parameters are requested until the vehicle answers, and no error is shown.
The same happens while the vehicle does not answer at all, for example because this ground station is the observer and not the pilot.

Although you can still fly the vehicle while the download is not complete it is not recommended.
Also the vehicle setup pages will not be available.

You can see the loss rate for your link from the [App Settings > Telemetry](../settings_view/telemetry.md) page.
Even a loss rate in the high single digits can lead to intermittent failures of the plan protocols.
Higher loss rates could lead to 100% failure.

There is also the more remote possibility of either firmware or QGC bugs.
To see the details of the back and forth message traffic of the protocol you can turn on the `FactSystem.ParameterManager` [console logging](../troubleshooting/console_logging.md) category.
