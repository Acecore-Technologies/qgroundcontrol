package org.mavlink.qgroundcontrol;

import android.content.Context;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;

/**
 * Advertises one DNS-SD (mDNS) service on the local network: the MAVLink forwarding link of this device,
 * which ground stations browsing for "_mavlink._udp" connect to.
 */
public final class MDNSManager {
    private static final String TAG = MDNSManager.class.getSimpleName();

    private static NsdManager nsdManager;
    private static NsdServiceInfo serviceInfo;
    private static NsdManager.RegistrationListener registrationListener;

    private MDNSManager() {
    }

    /**
     * Must be called once, from QGCActivity.onCreate().
     *
     * @param context Any application context.
     */
    public static synchronized void initialize(final Context context) {
        nsdManager = (NsdManager) context.getApplicationContext().getSystemService(Context.NSD_SERVICE);
        if (nsdManager == null) {
            QGCLogger.w(TAG, "NsdManager is unavailable; services cannot be advertised");
        }
    }

    /**
     * Stops advertising. Called from QGCActivity.onDestroy().
     */
    public static synchronized void cleanup() {
        stopBroadcast();
        nsdManager = null;
    }

    /**
     * Starts advertising a service. Only one service is advertised at a time: a different one replaces
     * the current one. Called from native code.
     *
     * @param serviceName Instance name of the service.
     * @param serviceType DNS-SD service type, for example "_mavlink._udp".
     * @param port        Port of the service.
     */
    public static synchronized void startBroadcast(final String serviceName, final String serviceType, final int port) {
        if (nsdManager == null) {
            QGCLogger.w(TAG, "Cannot advertise " + serviceName + ": NsdManager is unavailable");
            return;
        }

        if (isBroadcasting(serviceName, serviceType, port)) {
            QGCLogger.d(TAG, "Already advertising " + serviceName + ", type " + serviceType + ", port " + port);
            return;
        }

        stopBroadcast();

        final NsdServiceInfo info = new NsdServiceInfo();
        info.setServiceName(serviceName);
        info.setServiceType(serviceType);
        info.setPort(port);

        final NsdManager.RegistrationListener listener = new NsdManager.RegistrationListener() {
            @Override
            public void onRegistrationFailed(final NsdServiceInfo nsdServiceInfo, final int errorCode) {
                QGCLogger.w(TAG, "Registration of " + nsdServiceInfo.getServiceName() + " failed: " + errorCode);
            }

            @Override
            public void onUnregistrationFailed(final NsdServiceInfo nsdServiceInfo, final int errorCode) {
                QGCLogger.w(TAG, "Unregistration of " + nsdServiceInfo.getServiceName() + " failed: " + errorCode);
            }

            @Override
            public void onServiceRegistered(final NsdServiceInfo nsdServiceInfo) {
                QGCLogger.i(TAG, "Registered " + nsdServiceInfo.getServiceName());
            }

            @Override
            public void onServiceUnregistered(final NsdServiceInfo nsdServiceInfo) {
                QGCLogger.i(TAG, "Unregistered " + nsdServiceInfo.getServiceName());
            }
        };

        try {
            QGCLogger.i(TAG, "Advertising " + serviceName + ", type " + serviceType + ", port " + port);
            nsdManager.registerService(info, NsdManager.PROTOCOL_DNS_SD, listener);
        } catch (final Exception e) {
            // NsdManager rejects, among others, a service without a port
            QGCLogger.e(TAG, "Cannot advertise " + serviceName + ", type " + serviceType + ", port " + port, e);
            return;
        }

        serviceInfo = info;
        registrationListener = listener;
    }

    /**
     * Stops advertising the current service, if any.
     */
    public static synchronized void stopBroadcast() {
        if (registrationListener == null) {
            return;
        }

        try {
            nsdManager.unregisterService(registrationListener);
        } catch (final Exception e) {
            QGCLogger.e(TAG, "Failed to unregister " + serviceInfo.getServiceName(), e);
        }

        serviceInfo = null;
        registrationListener = null;
    }

    private static boolean isBroadcasting(final String serviceName, final String serviceType, final int port) {
        return (serviceInfo != null)
                && serviceInfo.getServiceName().equals(serviceName)
                && serviceInfo.getServiceType().equals(serviceType)
                && (serviceInfo.getPort() == port);
    }
}
