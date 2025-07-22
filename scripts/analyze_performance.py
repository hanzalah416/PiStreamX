#!/usr/bin/env python3
import os
import argparse
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt
from pathlib import Path

def load_session_data(server_log, client_log):
    """Load and merge server and client telemetry data."""
    # Load server data
    server_df = pd.read_csv(server_log)
    server_df = server_df.rename(columns={
        'captureTimeMs': 'server_captureTimeMs',
        'encodeTimeMs': 'server_encodeTimeMs',
        'sendTimeMs': 'server_sendTimeMs',
        'totalLatencyMs': 'server_totalLatencyMs',
        'packetSizeBytes': 'server_packetSizeBytes'
    })
    
    # Load client data
    client_df = pd.read_csv(client_log)
    client_df = client_df.rename(columns={
        'receiveTimeMs': 'client_receiveTimeMs',
        'decodeTimeMs': 'client_decodeTimeMs',
        'renderTimeMs': 'client_renderTimeMs',
        'totalLatencyMs': 'client_totalLatencyMs',
        'packetSizeBytes': 'client_packetSizeBytes'
    })
    
    # Merge on frameId
    merged_df = pd.merge(server_df, client_df, on='frameId', how='inner')
    
    # Calculate end-to-end latency
    merged_df['end_to_end_latencyMs'] = (
        merged_df['server_captureTimeMs'] + 
        merged_df['server_encodeTimeMs'] + 
        merged_df['server_sendTimeMs'] + 
        merged_df['client_receiveTimeMs'] + 
        merged_df['client_decodeTimeMs'] + 
        merged_df['client_renderTimeMs']
    )
    
    return merged_df

def plot_latency_histogram(df, output_dir):
    """Create a histogram of end-to-end latency."""
    plt.figure(figsize=(10, 6))
    plt.hist(df['end_to_end_latencyMs'], bins=50, alpha=0.75, color='blue')
    plt.axvline(df['end_to_end_latencyMs'].mean(), color='red', linestyle='dashed', linewidth=2)
    
    plt.title('End-to-End Latency Distribution')
    plt.xlabel('Latency (ms)')
    plt.ylabel('Frequency')
    plt.grid(True, alpha=0.3)
    
    # Add statistics
    mean = df['end_to_end_latencyMs'].mean()
    median = df['end_to_end_latencyMs'].median()
    p95 = df['end_to_end_latencyMs'].quantile(0.95)
    
    plt.annotate(f'Mean: {mean:.2f}ms\nMedian: {median:.2f}ms\n95th Percentile: {p95:.2f}ms',
                xy=(0.7, 0.8), xycoords='axes fraction',
                bbox=dict(boxstyle="round,pad=0.5", fc="white", alpha=0.8))
    
    plt.tight_layout()
    plt.savefig(os.path.join(output_dir, 'latency_histogram.png'), dpi=300)
    plt.close()

def plot_latency_components(df, output_dir):
    """Create a stacked bar chart of latency components."""
    # Calculate average times for each component
    components = [
        ('Capture', df['server_captureTimeMs'].mean()),
        ('Encode', df['server_encodeTimeMs'].mean()),
        ('Network Send', df['server_sendTimeMs'].mean()),
        ('Network Receive', df['client_receiveTimeMs'].mean()),
        ('Decode', df['client_decodeTimeMs'].mean()),
        ('Render', df['client_renderTimeMs'].mean())
    ]
    
    # Create the plot
    plt.figure(figsize=(12, 6))
    
    labels = [c[0] for c in components]
    values = [c[1] for c in components]
    
    # Cumulative values for stacked visualization
    cumulative = np.zeros(len(components))
    
    # Create colormap
    colors = plt.cm.viridis(np.linspace(0, 1, len(components)))
    
    # Plot each component
    bars = []
    for i, (label, value) in enumerate(components):
        bar = plt.bar(0, value, bottom=cumulative[i-1] if i > 0 else 0, 
               color=colors[i], width=0.5, label=label)
        bars.append(bar)
        
        # Update cumulative value
        if i < len(components) - 1:
            cumulative[i] = cumulative[i-1] + value if i > 0 else value
    
    # Add total latency annotation
    total = sum(values)
    plt.annotate(f'Total: {total:.2f}ms',
                xy=(0, total + 2), ha='center', va='bottom',
                bbox=dict(boxstyle="round,pad=0.5", fc="white", alpha=0.8))
    
    # Add component values
    for i, (bar, value) in enumerate(zip(bars, values)):
        height = bar[0].get_height()
        plt.text(bar[0].get_x() + bar[0].get_width()/2., 
                cumulative[i-1] + height/2 if i > 0 else height/2,
                f'{labels[i]}\n{value:.2f}ms', 
                ha='center', va='center', color='white', fontweight='bold')
    
    plt.title('Average Latency Components')
    plt.ylabel('Time (ms)')
    plt.xticks([])
    plt.grid(True, axis='y', alpha=0.3)
    
    plt.tight_layout()
    plt.savefig(os.path.join(output_dir, 'latency_components.png'), dpi=300)
    plt.close()

def plot_latency_timeline(df, output_dir):
    """Create a timeline of latency over the session."""
    plt.figure(figsize=(12, 6))
    
    plt.plot(df['frameId'], df['end_to_end_latencyMs'], label='End-to-End Latency', color='blue')
    plt.plot(df['frameId'], df['server_encodeTimeMs'], label='Encode Time', color='green')
    plt.plot(df['frameId'], df['client_decodeTimeMs'], label='Decode Time', color='red')
    
    # Calculate rolling average for smoothing
    window = min(100, len(df) // 10)  # 10% of total frames or 100, whichever is smaller
    if window > 0:
        rolling_avg = df['end_to_end_latencyMs'].rolling(window=window).mean()
        plt.plot(df['frameId'], rolling_avg, label=f'Moving Avg ({window} frames)', 
                color='black', linestyle='--')
    
    plt.title('Latency Timeline')
    plt.xlabel('Frame ID')
    plt.ylabel('Time (ms)')
    plt.grid(True, alpha=0.3)
    plt.legend()
    
    plt.tight_layout()
    plt.savefig(os.path.join(output_dir, 'latency_timeline.png'), dpi=300)
    plt.close()

def plot_frame_size_vs_latency(df, output_dir):
    """Create a scatter plot of frame size vs. latency."""
    plt.figure(figsize=(10, 6))
    
    plt.scatter(df['server_packetSizeBytes'] / 1024, df['end_to_end_latencyMs'], 
               alpha=0.5, color='blue')
    
    # Add trend line
    z = np.polyfit(df['server_packetSizeBytes'] / 1024, df['end_to_end_latencyMs'], 1)
    p = np.poly1d(z)
    plt.plot(df['server_packetSizeBytes'] / 1024, p(df['server_packetSizeBytes'] / 1024), 
            "r--", alpha=0.8)
    
    plt.title('Frame Size vs. End-to-End Latency')
    plt.xlabel('Frame Size (KB)')
    plt.ylabel('Latency (ms)')
    plt.grid(True, alpha=0.3)
    
    # Add correlation coefficient
    corr = df['server_packetSizeBytes'].corr(df['end_to_end_latencyMs'])
    plt.annotate(f'Correlation: {corr:.2f}',
                xy=(0.05, 0.95), xycoords='axes fraction',
                bbox=dict(boxstyle="round,pad=0.5", fc="white", alpha=0.8))
    
    plt.tight_layout()
    plt.savefig(os.path.join(output_dir, 'size_vs_latency.png'), dpi=300)
    plt.close()

def generate_summary_report(df, output_dir):
    """Generate a text summary of the session statistics."""
    # Basic statistics
    total_frames = len(df)
    session_duration_sec = (df['frameId'].max() - df['frameId'].min()) / 60  # Assuming ~60 FPS
    avg_fps = total_frames / session_duration_sec if session_duration_sec > 0 else 0
    
    # Latency statistics
    latency_stats = {
        'Mean Latency': df['end_to_end_latencyMs'].mean(),
        'Median Latency': df['end_to_end_latencyMs'].median(),
        '95th Percentile Latency': df['end_to_end_latencyMs'].quantile(0.95),
        'Min Latency': df['end_to_end_latencyMs'].min(),
        'Max Latency': df['end_to_end_latencyMs'].max(),
        'Latency Standard Deviation': df['end_to_end_latencyMs'].std()
    }
    
    # Component averages
    component_stats = {
        'Avg Capture Time': df['server_captureTimeMs'].mean(),
        'Avg Encode Time': df['server_encodeTimeMs'].mean(),
        'Avg Network Send Time': df['server_sendTimeMs'].mean(),
        'Avg Network Receive Time': df['client_receiveTimeMs'].mean(),
        'Avg Decode Time': df['client_decodeTimeMs'].mean(),
        'Avg Render Time': df['client_renderTimeMs'].mean()
    }
    
    # Frame size statistics
    size_stats = {
        'Avg Frame Size (KB)': df['server_packetSizeBytes'].mean() / 1024,
        'Min Frame Size (KB)': df['server_packetSizeBytes'].min() / 1024,
        'Max Frame Size (KB)': df['server_packetSizeBytes'].max() / 1024
    }
    
    # Write report
    with open(os.path.join(output_dir, 'session_summary.txt'), 'w') as f:
        f.write("PiPlayNow Session Performance Summary\n")
        f.write("====================================\n\n")
        
        f.write("Session Overview:\n")
        f.write(f"  Total Frames: {total_frames}\n")
        f.write(f"  Session Duration: {session_duration_sec:.2f} seconds\n")
        f.write(f"  Average FPS: {avg_fps:.2f}\n\n")
        
        f.write("Latency Statistics (ms):\n")
        for stat, value in latency_stats.items():
            f.write(f"  {stat}: {value:.2f}\n")
        f.write("\n")
        
        f.write("Component Timings (ms):\n")
        for stat, value in component_stats.items():
            f.write(f"  {stat}: {value:.2f}\n")
        f.write("\n")
        
        f.write("Frame Size Statistics:\n")
        for stat, value in size_stats.items():
            f.write(f"  {stat}: {value:.2f}\n")
        f.write("\n")
        
        # Add correlation information
        corr = df['server_packetSizeBytes'].corr(df['end_to_end_latencyMs'])
        f.write(f"Frame Size to Latency Correlation: {corr:.2f}\n")

def main():
    parser = argparse.ArgumentParser(description='PiPlayNow Performance Analysis Tool')
    parser.add_argument('--server-log', required=True, help='Path to server log CSV file')
    parser.add_argument('--client-log', required=True, help='Path to client log CSV file')
    parser.add_argument('--output-dir', default='analysis_results', help='Directory to save analysis results')
    
    args = parser.parse_args()
    
    # Create output directory if it doesn't exist
    output_dir = Path(args.output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)
    
    print(f"Loading session data from server log {args.server_log} and client log {args.client_log}...")
    df = load_session_data(args.server_log, args.client_log)
    
    print(f"Generating latency histogram...")
    plot_latency_histogram(df, output_dir)
    
    print(f"Generating latency components chart...")
    plot_latency_components(df, output_dir)
    
    print(f"Generating latency timeline...")
    plot_latency_timeline(df, output_dir)
    
    print(f"Generating frame size vs. latency plot...")
    plot_frame_size_vs_latency(df, output_dir)
    
    print(f"Generating summary report...")
    generate_summary_report(df, output_dir)
    
    print(f"Analysis complete! Results saved to {output_dir}")

if __name__ == "__main__":
    main()
